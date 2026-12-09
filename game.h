// =====================================================================
// game.h — Interface comum do jogo 
// =====================================================================
#pragma once // Fala para o compilador ler este arquivo apenas 1 vez, em caso de import duplo.

#include <semaphore.h> // POSIX sem_t
#include <atomic>
#include <deque>

// ---------------- Constantes (decisões do grupo) ----------------
//"constexpr" é definido em compile-time, enquanto "const" pode ser definido em run-time.
constexpr int BOARD_W        = 39;   // ímpar: existe uma célula central (19,19)
constexpr int BOARD_H        = 39; 
constexpr int INITIAL_LENGTH = 3;
constexpr int TICK_MS        = 150;
constexpr int MAX_POISON     = 3;
constexpr int NUM_SNAKES     = 2;

// ---------------- Tipos básicos ----------------
struct Point {
    int x, y;
};
inline bool operator==(Point a, Point b) { return a.x == b.x && a.y == b.y; }

enum class Direction { UP, DOWN, LEFT, RIGHT };

// O grid guarda só os itens. As cobras ficam em Snake::body.
enum class Cell { EMPTY, FOOD, POISON };

struct Snake {
    std::deque<Point> body;  // body.front() = cabeça, body.back() = cauda
    Direction dir;           // direção atual
    Point next_head;         // próxima coordenada da cabeça (Andŕé vai usar)
};

// ---------------- Estado compartilhado ----------------
// Qualquer leitura ou escrita destes campos (exceto 'running')
// deve acontecer com sem_board_mutex adquirido.
struct Game {
    Cell grid[BOARD_H][BOARD_W];
    Snake snakes[NUM_SNAKES];   // [0] = jogador, [1] = espelho
    Direction player_dir;       // última direção válida pedida pelo jogador
    int score;
    int high_score;
    int tick;
    const char* end_reason;     // motivo da derrota (André preenche o motivo)
    std::atomic<bool> running;  // atômico: lido por todas as threads sem semáforo; evita condições de corrida por ser atômico
};
extern Game game;

// ---------------- Semáforos ----------------
// sem_board_mutex          (inicia em 1) exclusão mútua do estado 'game' (apenas uma thread opera no tabuleiro por vez)
//                    wait/post: todas as threads que leem ou escrevem 'game' 
extern sem_t sem_board_mutex;

// sem_tick_start[i]  (inicia em 0) relógio diz para as cobras: "comece a fase 1"
//                    post: feito pelo relógio (libera as cobras)
//                    wait: feito pelas cobras (espera o relógio enviar um post)
extern sem_t sem_tick_start[NUM_SNAKES];

// sem_tick_done      (inicia em 0) cobra diz para o relógio: "terminei a fase 1" (barreira)
//                    post: feito pelas cobras (liberam relógio)
//                    wait: feito pelo relógio (espera as cobras enviarem um post)
extern sem_t sem_tick_done;

// sem_render         (inicia em 0) relógio triga a renderização: "novo estado pronto"
//                    post: feito pelo relógio (libera a render_thread)
//                    wait: feito pela thread de renderização (espera o relógio enviar um post)
extern sem_t sem_render;

//sem_poison_slots      (inicia em MAX_POISON) Controla as vagas livres para venenos no tabuleiro
//                      wait: feito pela thread "poison_thread", e feito antes de se colocar o veneno no tabuleiro
//                      post: feito pela função "resolve_tick", e ocorre quando uma cobra come um veneno
extern sem_t sem_poison_slots;

//sem_food_slots        (inicia em 1) Controla as vagas livres para a comida
//                      wait: feito pela thread "food_thread", e feito antes de se colocar a comida no tabuleiro
//                      post: feito pela função "resolve_tick", e ocorre quando uma cobra come a comida
extern sem_t sem_food_slots; 

// ---------------- Pessoa A (Fausto): motor (engine.cpp) ----------------
Direction opposite(Direction d);            // direção oposta de uma direção qualquer
Point move_point(Point p, Direction d);     // move o ponto na direção fornecida
Point mirror_point(Point p);                // reflete um ponto pelo centro do tabuleiro
void init_semaphores();                     // inicia os semáforos 
void destroy_semaphores();                  // mata os semáforos com segurança
void init_game();                           // inicia o jogo
void clock_thread();                        // threads responsável pelos ticks do jogo - coração do jogo
void snake_thread(int id);                  // thread responsável pelo gerenciamento dos atributos da cobrinha (posição, tamanho, etc)

// ---------------- Pessoa B (Leo): entrada e exibição ----------------
void ui_init();                  // inicializa ncurses
bool ui_restart_requested();    // consultada pela main apos ui_end
void ui_end();                   // finaliza ncurses
void input_thread();             // PRODUTOR: lê teclas e chama push_key
void render_thread();            // espera sem_render e desenha (com sem_board_mutex)
bool pop_key(Direction& out);    // CONSUMIDOR, NÃO bloqueia o clock (usar sem_trywait() em vez de sem_wait):
                                 // retorna false se não houver tecla

// ---------------- Pessoa C (André): itens e regras ----------------
void food_thread();             // Coloca comida no jogo
void poison_thread();           // Coloca veneno no jogo

// Chamada pelo relógio na FASE 2, com sem_board_mutex JÁ adquirido (ou seja, não precisa chamar sem_wait() dentro de resolve_tick(); a clock_thread vai assegurar a região crítica)
// Aplica movimentos e efeitos. Retorna true se o jogo acabou (e preenche game.end_reason).
bool resolve_tick(); // movimenta as cobras e avalia o que tudo que pode acontecer na nova posição (comida, veneno, derrota...)