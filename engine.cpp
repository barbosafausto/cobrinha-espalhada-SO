// =====================================================================
// engine.cpp — Pessoa A: motor do jogo e sincronização
//
// THREADS deste arquivo:
//   clock_thread      : marca o tick, comanda a barreira e a fase 2
//   snake_thread(0/1) : fase 1, calcula a próxima cabeça de cada cobra
//
// SEMÁFOROS usados aqui: sem_board_mutex, sem_tick_start[], sem_tick_done, sem_render
// =====================================================================
#include "game.h"

#include <chrono>
#include <thread>

// Definições reais das variáveis declaradas com 'extern' em game.h
Game game;

sem_t sem_board_mutex;
sem_t sem_tick_start[NUM_SNAKES];
sem_t sem_tick_done;
sem_t sem_render;
sem_t sem_poison_slots;
sem_t sem_food_slots;

// ---------------- Funções auxiliares ----------------
Direction opposite(Direction d) {
    switch (d) {
        case Direction::UP:    return Direction::DOWN;
        case Direction::DOWN:  return Direction::UP;
        case Direction::LEFT:  return Direction::RIGHT;
        case Direction::RIGHT: return Direction::LEFT;
    }
    return d;
}

Point move_point(Point p, Direction d) {
    switch (d) {
        case Direction::UP:    p.y--; break;
        case Direction::DOWN:  p.y++; break;
        case Direction::LEFT:  p.x--; break;
        case Direction::RIGHT: p.x++; break;
    }
    return p;
}

// Espelho vertical + horizontal = reflexão pelo centro do tabuleiro
Point mirror_point(Point p) {
    return {BOARD_W - 1 - p.x, BOARD_H - 1 - p.y};
}

// ---------------- Inicialização ----------------
void init_semaphores() {
    sem_init(&sem_board_mutex, 0, 1);   // binário: 1 = livre
    sem_init(&sem_tick_done, 0, 0);
    sem_init(&sem_render, 0, 0);
    sem_init(&sem_poison_slots, 0, MAX_POISON); //Inicializa o semáforo para controlar as vagas livres de veneno
    sem_init(&sem_food_slots, 0, 1); //Inicializa o semáforo para controlar as vagas livres da comida
    for (int i = 0; i < NUM_SNAKES; i++) sem_init(&sem_tick_start[i], 0, 0);
}

void destroy_semaphores() {
    sem_destroy(&sem_board_mutex);
    sem_destroy(&sem_tick_done);
    sem_destroy(&sem_render);
    sem_destroy(&sem_poison_slots); //Destrói o semáforo dos venenos
    sem_destroy(&sem_food_slots);  //Destrói o semáforo da comida
    for (int i = 0; i < NUM_SNAKES; i++) sem_destroy(&sem_tick_start[i]);
}

// Chamada antes de criar as threads (nenhuma concorrência ainda)
void init_game() {
    for (auto& row : game.grid)
        for (auto& c : row) c = Cell::EMPTY;

    // Cobra 0: à esquerda do centro, indo para a direita
    Snake& s0 = game.snakes[0];
    s0.body.clear();
    s0.dir = Direction::RIGHT;
    for (int i = 0; i < INITIAL_LENGTH; i++)
        s0.body.push_back({9 - i, BOARD_H / 2});   // cabeça em (9,19)
    s0.next_head = s0.body.front();

    // Cobra 1: reflexo exato da cobra 0
    Snake& s1 = game.snakes[1];
    s1.body.clear();
    s1.dir = opposite(s0.dir);
    for (Point p : s0.body) s1.body.push_back(mirror_point(p));  // cabeça em (29,19)
    s1.next_head = s1.body.front();

    game.player_dir = s0.dir;
    game.score = 0;
    game.tick = 0;
    game.end_reason = "";
    game.running = true;
}

// ---------------- THREAD: cobra (FASE 1) ----------------
// Cada cobra calcula a próxima posição da cabeça, SEM mover o corpo.
// Quem move de fato é resolve_tick() na fase 2.
void snake_thread(int id) {
    while (true) {
        sem_wait(&sem_tick_start[id]);   // dorme até o relógio liberar o tick
        if (!game.running) break;        // acordada só para encerrar

        sem_wait(&sem_board_mutex);      // --- início da seção crítica ---
        Snake& me = game.snakes[id];

        // Cobra 0 segue o jogador; cobra 1 faz o oposto (espelho)
        Direction wanted = (id == 0) ? game.player_dir
                                     : opposite(game.player_dir);

        // Proíbe meia-volta (andar para dentro do próprio corpo)
        if (wanted != opposite(me.dir)) me.dir = wanted;

        me.next_head = move_point(me.body.front(), me.dir);
        sem_post(&sem_board_mutex);      // --- fim da seção crítica ---

        sem_post(&sem_tick_done);        // avisa o relógio: "terminei"
    }
}

// ---------------- THREAD: relógio (tick + barreira + FASE 2) ----------------
void clock_thread() {
    while (game.running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(TICK_MS));

        // 0) Consome a tecla do buffer (parte do Leo) e guarda a direção
        Direction key;
        if (pop_key(key)) {
            sem_wait(&sem_board_mutex);
            game.player_dir = key;
            sem_post(&sem_board_mutex);
        }

        // A saida pedida pela UI foi processada pelo proprio relogio.
        // Nao iniciar uma nova barreira se a partida terminou.
        if (!game.running) break;

        // 1) Libera as duas cobras para a fase 1 (em paralelo)
        for (int i = 0; i < NUM_SNAKES; i++) sem_post(&sem_tick_start[i]);

        // 2) BARREIRA: espera as duas terminarem
        for (int i = 0; i < NUM_SNAKES; i++) sem_wait(&sem_tick_done);

        // 3) FASE 2: aplica tudo de uma vez, com exclusão mútua
        sem_wait(&sem_board_mutex);
        game.tick++;
        bool over = resolve_tick();      // regras que o André vai fazer
        if (over) game.running = false;
        sem_post(&sem_board_mutex);

        // 4) Avisa a renderização (parte do Leo) que há um novo estado
        sem_post(&sem_render);
    }

    // Encerramento: acorda quem pode estar dormindo num semáforo
    for (int i = 0; i < NUM_SNAKES; i++) sem_post(&sem_tick_start[i]);
    sem_post(&sem_render);
    sem_post(&sem_poison_slots); //Acorda a poison_thread
    sem_post(&sem_food_slots); //Acorda a food_thread
}