//As threads presentes nesse arquivo são poison_thread e food_thread, explicadas em suas respectivas posições no código
//Os semáforos presentes nesse arquivo são sem_poison_slots, sem_food_slots (contadores) e sem_board_mutex
#include "game.h"
#include <cstdlib>
#include <chrono>
#include <thread>

using namespace std;

//Nessa função, é checado se o objeto está dentro do tabuleiro, ou seja, não está "Out of Bounds".
static bool in_bounds(Point p){
    return p.x >= 0 && p.x < BOARD_W && p.y >= 0 && p.y < BOARD_H;
}

//Essa função diz se uma das cobras estão ou não em dada célula do tabuleiro
static bool is_snake_cell(Point p){
    for (int i = 0; i < game.snakes[0].body.size(); i++){
        if (game.snakes[0].body[i] == p){
            return true;
        }
    }
    for(int j = 0; j < game.snakes[1].body.size(); j++){
        if (game.snakes[1].body[j] == p){
            return true;
        }      
    }
        
    return false;
}

//Essa função procura a primeira célula livre disponível, que está vazia (sem nenhum objeto) e nem uma cobra
static bool find_free_cell(Point& out){
    const int MAX_TRIES = 200;

    for(int t = 0; t < MAX_TRIES; t++){
        Point p{rand() % BOARD_W, rand() % BOARD_H}; //x vai ir de [0,W) e y vai ir de [0,H)
    
        if(game.grid[p.y][p.x] == Cell::EMPTY && !is_snake_cell(p)){
            out = p; //Entrega a célula vazia para a célula que chamou a função
            return true;
        }
    }

    return false;
}

//Thread que controla o aparecimento (também chamado de spawn) de venenos no tabuleiro
void poison_thread(){
    while (game.running){
        this_thread::sleep_for(chrono::milliseconds(2000)); 
        //A cada 2 segundos, a thread ativa e produz um veneno (caso ainda não tenha atingido o limite)

        sem_wait(&sem_poison_slots);
        //Pega um "espaço" livre para colocar um veneno (na contagem do semáforo), fazendo o wait no semáforo para
        //quando atingir o limite fazer essa thread esperar

        if(!game.running) break;
        //Checagem caso a thread tenha sido acordada apenas para finalizar o jogo

        sem_wait(&sem_board_mutex);
        //Acesso à região crítica do tabuleiro, por isso wait no mutex. É feito após o outro semáforo para evitar deadlock
        Point p;
        if(find_free_cell(p)){ //Encontra uma célula vazia para colocar o veneno
            game.grid[p.y][p.x] = Cell::POISON;
        } else{
            sem_post(&sem_poison_slots); //Se não conseguir colocar o veneno, devolve a vaga
        }
        sem_post(&sem_board_mutex); //Sai e libera a região crítica
    }
}

//Thread que controla o aparecimento da comida (as maçãs do jogo Snake) no tabuleiro
void food_thread(){
    while(game.running){
        this_thread::sleep_for(chrono::milliseconds(2000));
        //A cada 2 segundos, a thread ativa e produz uma comida (caso ainda não tenha atingido o limite)

        sem_wait(&sem_food_slots);
        //Pega um "espaço" livre para colocar uma comida (na contagem do semáforo), fazendo o wait no semáforo para
        //quando atingir o limite fazer essa thread esperar

        if(!game.running) break;
        //Checagem caso a thread tenha sido acordada apenas para finalizar o jogo

        sem_wait(&sem_board_mutex);
        //Acesso à região crítica do tabuleiro, por isso wait no mutex
        Point p;
        if(find_free_cell(p)){ //Encontra uma célula vazia para colocar a comida
            game.grid[p.y][p.x] = Cell::FOOD;
        } else{
            sem_post(&sem_food_slots); //Se não conseguir colocar a comida, devolve a vaga
        }
        sem_post(&sem_board_mutex); //Sai e libera a região crítica
    }
}

//Uma função que é verdadeira quando p bater em algum corpo depois do movimento
static bool hits_body(Point p, const bool grows[]){
    for(int j = 0; j < NUM_SNAKES; j++){
        const deque<Point>& body = game.snakes[j].body;
        for(size_t k = 0; k < body.size(); k++){
            bool is_tail = (k == body.size() - 1);
            if(is_tail && !grows[j]) continue; //A célula ocupada pela cauda ficará livre, pois a cauda sairá dela
            if (body[k] == p) return true; //Haverá colisão
        }
    }
    return false; //Não haverá colisão
}

//Função que marca o motivo da perda no jogo (motivo de Game Over), e que atualiza a maior pontuação caso a pontuação dessa rodada for maior
static bool lose(const char* reason){
    game.end_reason = reason;
    if(game.score > game.high_score){
        game.high_score = game.score;
    }
    return true;
}

//Representa a fase 2 do tick, e resolve o que irá acontecer em seguida no jogo
//O mutex já estará travado quando for chamado, então não será dado wait nele de novo, a fim de evitar um deadlock
//Irá retornar verdadeiro se o jogo acabou
bool resolve_tick(){
    bool grows[NUM_SNAKES]; //È verdadeiro se a cobra come comida nesse tick
    bool poisoned[NUM_SNAKES]; //É verdadeiro se a cobra come veneno nesse tick

    for(int i = 0; i < NUM_SNAKES; i++){
        Point h = game.snakes[i].next_head;
        grows[i] = in_bounds(h) && game.grid[h.y][h.x] == Cell::FOOD; //Se a cobra irá se movimentar em direção a uma comida, cresce
        poisoned[i] = in_bounds(h) && game.grid[h.y][h.x] == Cell::POISON; //Se ela se movimentar para um veneno, ficará envenenada
    }

    Point n0 = game.snakes[0].next_head;
    Point n1 = game.snakes[1].next_head;

    if(!in_bounds(n0) || !in_bounds(n1)){ //Se uma das cobras estiver indo pra fora do tabuleiro, irá bater numa parede
        return lose("Uma cobra bateu na parede"); 
    }

    if(n0 == n1){ //Se o espaço que as duas cabeças forem ocupar for o mesmo, elas irão se colidir
        return lose("As cobras bateram de frente");
    }

    if(n0 == game.snakes[1].body.front() && n1 == game.snakes[0].body.front()){ //Se o próximo espaço de uma das cabeças for a cabeça de outra cobra, elas colidirão
        return lose("Uma cobra bateu na outra");
    }

    if(hits_body(n0, grows) || hits_body(n1, grows)){ //Se o próximo espaço de uma das cobras for um corpo, inclusive o próprio, haverá uma colisão
        return lose("Uma cobra bateu em um corpo"); 
    }

    for(int i = 0; i < NUM_SNAKES; i++){ //Se uma cobra for envenenada até ficar com tamanho menor que 1, é Game Over também
        int new_size = (int)game.snakes[i].body.size() + (grows[i] ? 1 : 0) - (poisoned[i] ? 1 : 0);
        if(new_size < 1){
            return lose("Uma cobra ficou com tamanho menor que 1");
        }
    }

    for(int i = 0; i < NUM_SNAKES; i++){ //Se não houve game over, as cobras continuam seu movimento
        Snake& s = game.snakes[i];
        Point h = s.next_head;

        s.body.push_front(h); //Cabeça nova aparece no espaço para o qual a cobra irá se movimentar
        if(!grows[i]) s.body.pop_back(); //Se a cobra não tiver comido, sua cauda irá acompanhar seu corpo e deixará o espaço que ocupava

        if(poisoned[i]){
            s.body.pop_back(); //Se a cobra for envenenada ela irá perder 1 segmento e ficará menor
            game.grid[h.y][h.x] = Cell::EMPTY;
            sem_post(&sem_poison_slots); //Libera a vaga do veneno
        }
        if(grows[i]){
            game.grid[h.y][h.x] = Cell::EMPTY;
            sem_post(&sem_food_slots); //Liberar a vaga da comida
            game.score++; //A pontuação aumenta conforme a cobra come comida
        }
    }
    return false;
}

