// ui.cpp — Pessoa B: entrada e interface do jogo.
#include "game.h"
#include <ncurses.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace {
constexpr int BUFFER_SIZE = 8;
std::array<Direction, BUFFER_SIZE> key_buffer{};
int head = 0, tail = 0;
sem_t sem_empty, sem_full, sem_key_mutex, sem_ui_mutex;
std::atomic<bool> quit_requested{false};
bool restart_requested = false;

// Trata interrupcoes de sem_wait sem perder a operacao down.
void wait_sem(sem_t& sem) {
    while (sem_wait(&sem) == -1) {
        if (errno != EINTR) { std::perror("sem_wait"); std::abort(); }
    }
}

bool try_sem(sem_t& sem) {
    for (;;) {
        if (sem_trywait(&sem) == 0) return true;
        if (errno == EAGAIN) return false;
        if (errno != EINTR) { std::perror("sem_trywait"); std::abort(); }
    }
}

void init_sem(sem_t& sem, unsigned value) {
    if (sem_init(&sem, 0, value) == -1) {
        std::perror("sem_init"); std::abort();
    }
}

void init_key_buffer() {
    head = tail = 0;
    init_sem(sem_empty, BUFFER_SIZE);
    init_sem(sem_full, 0);
    init_sem(sem_key_mutex, 1);
}

void destroy_key_buffer() {
    sem_destroy(&sem_empty);
    sem_destroy(&sem_full);
    sem_destroy(&sem_key_mutex);
}

// PRODUTOR: reserva uma vaga antes de entrar na secao critica.
// Buffer cheio: descarta a nova tecla, sem bloquear a entrada.
bool push_key(Direction key) {
    if (!try_sem(sem_empty)) return false;
    wait_sem(sem_key_mutex);
    key_buffer[tail] = key;
    tail = (tail + 1) % BUFFER_SIZE;
    sem_post(&sem_key_mutex);
    sem_post(&sem_full);
    return true;
}

bool decode_key(int key, Direction& direction) {
    switch (key) {
        case KEY_UP: case 'w': case 'W': direction = Direction::UP; return true;
        case KEY_DOWN: case 's': case 'S': direction = Direction::DOWN; return true;
        case KEY_LEFT: case 'a': case 'A': direction = Direction::LEFT; return true;
        case KEY_RIGHT: case 'd': case 'D': direction = Direction::RIGHT; return true;
        default: return false;
    }
}

// Copia o estado sob exclusao mutua; desenha fora da secao critica.
struct Snapshot {
    Cell grid[BOARD_H][BOARD_W];
    std::array<std::deque<Point>, NUM_SNAKES> bodies;
    int score, high_score, tick;
    bool running;
};

Snapshot snapshot_game() {
    Snapshot frame{};
    wait_sem(sem_board_mutex);
    std::memcpy(frame.grid, game.grid, sizeof(frame.grid));
    for (int i = 0; i < NUM_SNAKES; ++i) frame.bodies[i] = game.snakes[i].body;
    frame.score = game.score;
    frame.high_score = std::max(game.high_score, game.score);
    frame.tick = game.tick;
    frame.running = game.running.load();
    sem_post(&sem_board_mutex);
    return frame;
}

void line_at(int row, const char* text) {
    if (row >= 0 && row < LINES && COLS > 1)
        mvaddnstr(row, 0, text, COLS - 1);
}

void draw_frame(const Snapshot& frame) {
    erase();
    char status[160];
    std::snprintf(status, sizeof(status), "Pontos: %d | Recorde: %d | Tick: %d",
                  frame.score, frame.high_score, frame.tick);
    line_at(0, status);
    std::snprintf(status, sizeof(status), "Cobra 1: %zu | Cobra 2: %zu | Setas/WASD | Q: sair",
                  frame.bodies[0].size(), frame.bodies[1].size());
    line_at(1, status);
    if (LINES < 9 || COLS < 12) {
        line_at(3, "Amplie o terminal."); refresh(); return;
    }

    // Janela de visualizacao: tabuleiro completo se houver espaco.
    // Em terminais pequenos, acompanha a cabeca do jogador.
    const int height = std::min(BOARD_H, LINES - 5);
    const int width = std::min(BOARD_W, COLS - 3);
    const Point focus = frame.bodies[0].empty() ? Point{BOARD_W/2, BOARD_H/2}
                                               : frame.bodies[0].front();
    const int x0 = std::clamp(focus.x - width/2, 0, BOARD_W - width);
    const int y0 = std::clamp(focus.y - height/2, 0, BOARD_H - height);
    std::snprintf(status, sizeof(status), "Visao: x=%d..%d y=%d..%d | *=comida x=veneno",
                  x0, x0+width-1, y0, y0+height-1);
    line_at(2, status);
    const int top = 3;
    for (int x = 0; x < width + 2; ++x) {
        mvaddch(top, x, '-');
        mvaddch(top + height + 1, x, '-');
    }
    for (int y = 0; y < height; ++y) {
        mvaddch(top + 1 + y, 0, '|');
        mvaddch(top + 1 + y, width + 1, '|');
        for (int x = 0; x < width; ++x) {
            Cell c = frame.grid[y+y0][x+x0];
            char symbol = c == Cell::FOOD ? '*' : c == Cell::POISON ? 'x' : ' ';
            mvaddch(top + 1 + y, x + 1, symbol);
        }
    }
    for (int id = 0; id < NUM_SNAKES; ++id) {
        bool first = true;
        for (Point p : frame.bodies[id]) {
            if (p.x >= x0 && p.x < x0+width && p.y >= y0 && p.y < y0+height) {
                char symbol = id == 0 ? (first ? '@' : 'o') : (first ? 'O' : '+');
                mvaddch(top + 1 + p.y-y0, 1 + p.x-x0, symbol);
            }
            first = false;
        }
    }
    refresh();
}
} // namespace

// CONSUMIDOR: chamado exclusivamente pela thread do relogio.
// O pedido de saida e aplicado aqui, antes da barreira do proximo tick.
bool pop_key(Direction& out) {
    if (quit_requested.load()) {
        wait_sem(sem_board_mutex);
        game.end_reason = "Saida solicitada pelo jogador";
        game.running = false;
        sem_post(&sem_board_mutex);
        return false;
    }
    if (!try_sem(sem_full)) return false;
    wait_sem(sem_key_mutex);
    out = key_buffer[head];
    head = (head + 1) % BUFFER_SIZE;
    sem_post(&sem_key_mutex);
    sem_post(&sem_empty);
    return true;
}

// THREAD: entrada. Leitura nao bloqueante, sem manter o semaforo durante o sono.
void input_thread() {
    while (game.running.load() && !quit_requested.load()) {
        wait_sem(sem_ui_mutex);
        int key = getch();
        sem_post(&sem_ui_mutex);
        if (key == 'q' || key == 'Q') {
            quit_requested = true;
            break;
        }
        Direction direction;
        if (decode_key(key, direction)) push_key(direction);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

// THREAD: renderizacao. Bloqueia ate o relogio anunciar um novo estado.
void render_thread() {
    for (;;) {
        wait_sem(sem_render);
        Snapshot frame = snapshot_game();
        wait_sem(sem_ui_mutex);
        draw_frame(frame);
        sem_post(&sem_ui_mutex);
        if (!frame.running) break;
    }
}

// Executada pela main antes da criacao das threads.
void ui_init() {
    const bool restarting = restart_requested;
    restart_requested = false;
    quit_requested = false;
    init_key_buffer();
    init_sem(sem_ui_mutex, 1);
    initscr();
    cbreak(); noecho(); keypad(stdscr, TRUE); curs_set(0);
    nodelay(stdscr, FALSE);
    if (!restarting) {
        erase();
        line_at(0, "COBRINHA ESPELHADA");
        line_at(2, "Setas ou WASD: mover | Q: sair");
        line_at(3, "@/o: jogador | O/+: espelho");
        line_at(4, "*: comida | x: veneno");
        line_at(6, "ENTER: jogar | Q: sair");
        refresh();
        for (;;) {
            int key = getch();
            if (key == '\n' || key == '\r' || key == KEY_ENTER) break;
            if (key == 'q' || key == 'Q') { quit_requested = true; break; }
        }
    }
    nodelay(stdscr, TRUE);
    // Nenhuma thread existe ainda: primeiro quadro ja pode ser mostrado.
    draw_frame(snapshot_game());
}

// Executada pela main depois de TODOS os joins.
void ui_end() {
    game.high_score = std::max(game.high_score, game.score);
    erase();
    char status[160];
    line_at(0, "FIM DE JOGO");
    line_at(2, game.end_reason ? game.end_reason : "");
    std::snprintf(status, sizeof(status), "Pontos: %d | Recorde: %d", game.score, game.high_score);
    line_at(3, status);
    if (!quit_requested.load()) {
        line_at(5, "R: reiniciar | Q: sair");
        refresh();
        nodelay(stdscr, FALSE);
        for (;;) {
            int key = getch();
            if (key == 'r' || key == 'R') { restart_requested = true; break; }
            if (key == 'q' || key == 'Q') break;
        }
    }
    endwin();
    destroy_key_buffer();
    sem_destroy(&sem_ui_mutex);
}

bool ui_restart_requested() { return restart_requested; }
