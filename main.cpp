// =====================================================================
// main.cpp — Fausto: criação e encerramento das threads
// =====================================================================
#include "game.h"

#include <cstdio>
#include <thread>
#include <ctime>

using namespace std;

int main() {
    srand(time(nullptr));
    init_semaphores();
    init_game();          // ANTES das threads 
    ui_init();

    // Criação das threads
    thread t_clock(clock_thread);
    thread t_snake0(snake_thread, 0);
    thread t_snake1(snake_thread, 1);
    thread t_input(input_thread);
    thread t_render(render_thread);
    thread t_food(food_thread);
    thread t_poison(poison_thread);

    // Espera todas terminarem (o relógio encerra primeiro e acorda as outras)
    t_clock.join();
    t_snake0.join();
    t_snake1.join();
    t_render.join();
    t_input.join();
    t_food.join();
    t_poison.join();

    ui_end();
    printf("Fim de jogo no tick %d: %s\n", game.tick, game.end_reason);

    destroy_semaphores();  // só depois de TODOS os joins
    do {
        init_semaphores();
        init_game();          // ANTES das threads 
        ui_init();

        // Criação das threads
        thread t_clock(clock_thread);
        thread t_snake0(snake_thread, 0);
        thread t_snake1(snake_thread, 1);
        thread t_input(input_thread);
        thread t_render(render_thread);
        thread t_food(food_thread);
        thread t_poison(poison_thread);

        // Espera todas terminarem (o relógio encerra primeiro e acorda as outras)
        t_clock.join();
        t_snake0.join();
        t_snake1.join();
        t_render.join();
        t_input.join();
        t_food.join();
        t_poison.join();

        ui_end();
        printf("Fim de jogo no tick %d: %s\n", game.tick, game.end_reason);

        destroy_semaphores();  // só depois de TODOS os joins
    } while (ui_restart_requested());

    return 0;
}