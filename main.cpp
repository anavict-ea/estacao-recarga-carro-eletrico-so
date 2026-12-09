// Sistema de Gerenciamento de Estacoes de Recarga
// Disciplina: Sistemas Operacionais - Projeto Pratico
// Compilacao: g++ -Wall -Wextra -pthread -std=c++17 main.cpp -o simulador
// Execucao:   ./simulador [cenario: 1|2|3|4|5|todos]  (padrao: 1)

#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <vector>
#include <string>
#include <cstdlib>
#include <ctime>
#include <chrono>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>

const int NUM_ESTACOES = 4;
const int POTENCIA_MAX = 100;


// ESTRUTURA DE DADOS DO VEICULO
struct Veiculo {
    int id;
    int potencia;
    int tempo_recarga;
    int atraso_chegada_ms;
    int estacao_alocada;
    sem_t sem_liberado;
};


// RECURSOS COMPARTILHADOS E MECANISMOS DE SINCRONIZACAO

std::vector<int> estacoes(NUM_ESTACOES, 0);
int potencia_em_uso = 0;
std::vector<Veiculo*> fila_espera;

// Mecanismos de sincronizacao
pthread_mutex_t mutex_estado = PTHREAD_MUTEX_INITIALIZER;
sem_t sem_estacoes;
sem_t sem_log;

// Controle de tempo relativo e arquivo de registro (log)
std::chrono::steady_clock::time_point inicio_simulacao;
std::ofstream arquivo_log;


// FUNCOES AUXILIARES
double tempo_decorrido() {
    auto agora = std::chrono::steady_clock::now();
    std::chrono::duration<double> diff = agora - inicio_simulacao;
    return diff.count();
}

void registrar_log(const std::string& mensagem, int pot_total_atual) {
    sem_wait(&sem_log);

    std::ostringstream oss;
    oss << "[" << std::fixed << std::setprecision(1) << std::setw(4)
        << std::setfill('0') << tempo_decorrido() << "s] "
        << mensagem
        << " [Potencia total: " << pot_total_atual << "/" << POTENCIA_MAX << " kW]";

    std::string linha = oss.str();
    std::cout << linha << std::endl;
    if (arquivo_log.is_open()) {
        arquivo_log << linha << std::endl;
        arquivo_log.flush();
    }

    sem_post(&sem_log);
}

int encontrar_estacao_livre() {
    for (int i = 0; i < NUM_ESTACOES; i++) {
        if (estacoes[i] == 0) {
            return i;
        }
    }
    return -1;
}

int contar_estacoes_livres() {
    int livres = 0;
    for (int i = 0; i < NUM_ESTACOES; i++) {
        if (estacoes[i] == 0) {
            livres++;
        }
    }
    return livres;
}

void alocar_recursos(Veiculo* v, int idx_estacao) {
    sem_wait(&sem_estacoes); // Decrementa semaforo contador de vagas
    estacoes[idx_estacao] = v->id;
    potencia_em_uso += v->potencia;
    v->estacao_alocada = idx_estacao;

    std::ostringstream msg;
    msg << "V" << v->id << " iniciou recarga na estacao " << (idx_estacao + 1)
        << " (" << v->potencia << " kW, duracao " << v->tempo_recarga << "s).";
    registrar_log(msg.str(), potencia_em_uso);
}

void escalonar_fila_espera() {
    auto it = fila_espera.begin();
    while (it != fila_espera.end()) {
        int idx_estacao = encontrar_estacao_livre();
        if (idx_estacao == -1) {
            break; // Nao ha mais estacoes livres
        }

        Veiculo* aguardando = *it;
        if (potencia_em_uso + aguardando->potencia <= POTENCIA_MAX) {
            alocar_recursos(aguardando, idx_estacao);
            it = fila_espera.erase(it);
            sem_post(&aguardando->sem_liberado);
        } else {
            ++it;
        }
    }
}


// ROTINA DE EXECUÇÃO DOS VEÍCULOS
void* rotina_veiculo(void* arg) {
    Veiculo* v = (Veiculo*) arg;

    // Simula o instante de chegada do veiculo ao estacionamento
    if (v->atraso_chegada_ms > 0) {
        usleep(v->atraso_chegada_ms * 1000);
    }

    //Chegada, verificacao e solicitacao de recursos
    pthread_mutex_lock(&mutex_estado);

    //Registrar a chegada do veiculo ao estacionamento
    {
        std::ostringstream msg;
        msg << "V" << v->id << " chegou ao estacionamento (solicita "
            << v->potencia << " kW).";
        registrar_log(msg.str(), potencia_em_uso);
    }

    //Solicitar uma estacao de recarga e a potencia eletrica necessaria
    int idx_estacao = encontrar_estacao_livre();
    bool precisa_esperar = false;

    if (idx_estacao != -1 && (potencia_em_uso + v->potencia <= POTENCIA_MAX)) {
        //Ocupar estacao e reservar potencia
        alocar_recursos(v, idx_estacao);
    } else {
        // Nao ha estacao livre ou potencia suficiente: entra na fila de espera
        precisa_esperar = true;
        fila_espera.push_back(v);
    }

    pthread_mutex_unlock(&mutex_estado);

    //  Aguardar ate ser acordado
    if (precisa_esperar) {
        sem_wait(&v->sem_liberado);
    }

    // Realizar a recarga durante o tempo determinado
    sleep(v->tempo_recarga);

    // Finalizacao, liberacao de recursos e escalonamento
    pthread_mutex_lock(&mutex_estado);

    int estacao_usada = v->estacao_alocada;

    // Finalizar a recarga e liberar a estacao e a potencia utilizada
    {
        std::ostringstream msg;
        msg << "V" << v->id << " finalizou recarga na estacao "
            << (estacao_usada + 1) << ".";
        registrar_log(msg.str(), potencia_em_uso);
    }

    estacoes[estacao_usada] = 0;
    potencia_em_uso -= v->potencia;
    v->estacao_alocada = -1;
    sem_post(&sem_estacoes); // Libera uma vaga no semaforo contador

    {
        std::ostringstream msg;
        msg << "V" << v->id << " liberou a estacao " << (estacao_usada + 1)
            << " (" << v->potencia << " kW).";
        registrar_log(msg.str(), potencia_em_uso);
    }

    // Verifica se veiculos na fila de espera ja podem iniciar a recarga
    escalonar_fila_espera();

    //Registrar a saida do veiculo
    {
        std::ostringstream msg;
        msg << "V" << v->id << " saiu do estacionamento.";
        registrar_log(msg.str(), potencia_em_uso);
    }

    pthread_mutex_unlock(&mutex_estado);

    pthread_exit(NULL);
}


// EXECUCAO DE UM CENARIO DE SIMULACAO

void executar_simulacao(const std::string& nome_cenario,
                        const std::string& nome_arquivo_log,
                        std::vector<Veiculo> veiculos) {
    // Reinicializa estado global para o cenario
    estacoes.assign(NUM_ESTACOES, 0);
    potencia_em_uso = 0;
    fila_espera.clear();

    // Inicializa semaforos globais
    sem_init(&sem_estacoes, 0, NUM_ESTACOES);
    sem_init(&sem_log, 0, 1);

    // Abre arquivo de log
    arquivo_log.open(nome_arquivo_log);

    std::cout << "\n======================================================================\n";
    std::cout << "CENARIO: " << nome_cenario << "\n";
    std::cout << "Estacoes: " << NUM_ESTACOES << " | Potencia Maxima: " << POTENCIA_MAX
              << " kW | Veiculos: " << veiculos.size() << "\n";
    std::cout << "======================================================================\n";

    if (arquivo_log.is_open()) {
        arquivo_log << "======================================================================\n";
        arquivo_log << "CENARIO: " << nome_cenario << "\n";
        arquivo_log << "Estacoes: " << NUM_ESTACOES << " | Potencia Maxima: " << POTENCIA_MAX
                    << " kW | Veiculos: " << veiculos.size() << "\n";
        arquivo_log << "======================================================================\n";
    }

    int n = (int) veiculos.size();
    std::vector<pthread_t> threads(n);

    // Inicializa semaforo de cada veiculo
    for (int i = 0; i < n; i++) {
        veiculos[i].estacao_alocada = -1;
        sem_init(&veiculos[i].sem_liberado, 0, 0);
    }

    inicio_simulacao = std::chrono::steady_clock::now();

    // Cria uma thread independente para cada veiculo
    for (int i = 0; i < n; i++) {
        int rc = pthread_create(&threads[i], NULL, rotina_veiculo, (void*) &veiculos[i]);
        if (rc) {
            std::cerr << "Erro em pthread_create() para V" << veiculos[i].id
                      << " - codigo de retorno: " << rc << std::endl;
            exit(EXIT_FAILURE);
        }
    }

    // Aguarda o encerramento de todas as threads antes de finalizar o cenario
    for (int i = 0; i < n; i++) {
        pthread_join(threads[i], NULL);
    }

    // Destroi semaforos individuais e globais
    for (int i = 0; i < n; i++) {
        sem_destroy(&veiculos[i].sem_liberado);
    }
    sem_destroy(&sem_estacoes);
    sem_destroy(&sem_log);

    std::ostringstream fim;
    fim << "Simulacao concluida em " << std::fixed << std::setprecision(1)
        << tempo_decorrido() << "s. Todos os " << n << " veiculos foram atendidos.";
    std::cout << "----------------------------------------------------------------------\n";
    std::cout << fim.str() << "\n";
    std::cout << "Log salvo em: " << nome_arquivo_log << "\n";

    if (arquivo_log.is_open()) {
        arquivo_log << "----------------------------------------------------------------------\n";
        arquivo_log << fim.str() << "\n";
        arquivo_log.close();
    }
}


// CENARIOS DE TESTE

// Cenario 1: tabela do roteiro
std::vector<Veiculo> criar_cenario_base() {
    std::vector<Veiculo> v = {
        {1, 30, 5, 0, -1, {}},
        {2, 40, 8, 0, -1, {}},
        {3, 50, 6, 0, -1, {}},
        {4, 20, 4, 0, -1, {}},
        {5, 30, 7, 0, -1, {}},
        {6, 60, 5, 0, -1, {}},
        {7, 40, 6, 0, -1, {}},
        {8, 20, 5, 0, -1, {}}
    };

    // Gera intervalos 10 intervalos aleatorios de chegada para maior variabilidade
    // permite chegadas simultaneas
    int acumulado_ms = 0;
    for (size_t i = 0; i < v.size(); i++) {
        if (i > 0) {
            int passo = (std::rand() % 10) * 250;
            acumulado_ms += passo;
        }
        int vai_atrasar = (std::rand() % 20); // chance de 10% que veiculos atrasem e cheguem no meio do cenario
        int atraso = 0;

        if (vai_atrasar == 4) {
            atraso = (std::rand() % 8) * 625; // ate 5 segundos de atraso, baseado na duracao dos logs anteriores
        }

        v[i].atraso_chegada_ms = acumulado_ms + atraso;
    }
    return v;
}

// Cenario 2: Concorrencia de chegada (todos chegam simultaneamente em t = 0)
std::vector<Veiculo> criar_cenario_concorrencia_chegada() {
    return {
        {1, 30, 3, 0, -1, {}},
        {2, 40, 4, 0, -1, {}},
        {3, 30, 2, 0, -1, {}},
        {4, 20, 3, 0, -1, {}},
        {5, 50, 3, 0, -1, {}},
        {6, 20, 2, 0, -1, {}}
    };
}

// Cenario 3: Limite de potencia (soma > 100 kW com estacoes fisicas livres)
std::vector<Veiculo> criar_cenario_limite_potencia() {
    return {
        {1, 60, 4,   0, -1, {}},
        {2, 50, 3, 100, -1, {}},
        {3, 40, 2, 200, -1, {}},
        {4, 60, 3, 300, -1, {}},
        {5, 50, 2, 400, -1, {}}
    };
}

// Cenario 4: Limite de estacoes (V > E com potencia disponivel sobrando)
std::vector<Veiculo> criar_cenario_limite_estacoes() {
    return {
        {1, 20, 4,   0, -1, {}},
        {2, 20, 3,   0, -1, {}},
        {3, 20, 5,   0, -1, {}},
        {4, 20, 2,   0, -1, {}},
        {5, 20, 3, 100, -1, {}},
        {6, 20, 2, 100, -1, {}}
    };
}

// Cenario 5: Alta concorrencia (50 veiculos com perfis aleatorios e chegadas em rajadas)
std::vector<Veiculo> criar_cenario_alta_concorrencia() {
    std::vector<Veiculo> v;
    int acumulado_ms = 0;
    for (size_t i = 0; i < 50; i++) {
        int potencia = (std::rand() % 50) + 15; //pot min = 15 max = 65
        int tempo = (std::rand() % 5) + 1; //tempo min = 1 max = 6

        int passo = (std::rand() % 10) * 250;
        acumulado_ms += passo;

        int vai_atrasar = (std::rand() % 20); // chance de 5% que veiculos atrasem e cheguem no meio do cenario
        int atraso = 0;

        if (vai_atrasar == 11) {
            atraso = (std::rand() % 20) * 500; // ate 10 segundos de atraso, baseado na duracao dos logs anteriores
        }

        v.push_back({(int)i + 1, potencia, tempo, (acumulado_ms + atraso), -1, {}});
    }
    return v;
}

// FUNCAO PRINCIPAL

int main(int argc, char* argv[]) {
    std::srand(42); // Semente fixa para reprodutibilidade

    std::string opcao = "1";
    if (argc > 1) {
        opcao = argv[1];
    }

    if (opcao == "1") {
        executar_simulacao("1 - Cenario Base do Roteiro (V1 a V8, chegadas aleatorias)",
                           "log_cenario1_base.txt", criar_cenario_base());
    } else if (opcao == "2") {
        executar_simulacao("2 - Concorrencia de Chegada (Chegadas Simultaneas)",
                           "log_cenario2_chegada.txt", criar_cenario_concorrencia_chegada());
    } else if (opcao == "3") {
        executar_simulacao("3 - Limite de Potencia (Soma > 100 kW com Vagas Livres)",
                           "log_cenario3_potencia.txt", criar_cenario_limite_potencia());
    } else if (opcao == "4") {
        executar_simulacao("4 - Limite de Estacoes (V > E com Potencia Disponivel)",
                           "log_cenario4_estacoes.txt", criar_cenario_limite_estacoes());
    } else if (opcao == "5") {
        executar_simulacao("5 - Alta Concorrencia (50 veiculos aleatorios)",
                           "log_cenario5_alta_concorrencia.txt", criar_cenario_alta_concorrencia());
    } else if (opcao == "todos") {
        executar_simulacao("1 - Cenario Base do Roteiro (V1 a V8, chegadas aleatorias)",
                           "log_cenario1_base.txt", criar_cenario_base());
        executar_simulacao("2 - Concorrencia de Chegada (Chegadas Simultaneas)",
                           "log_cenario2_chegada.txt", criar_cenario_concorrencia_chegada());
        executar_simulacao("3 - Limite de Potencia (Soma > 100 kW com Vagas Livres)",
                           "log_cenario3_potencia.txt", criar_cenario_limite_potencia());
        executar_simulacao("4 - Limite de Estacoes (V > E com Potencia Disponivel)",
                           "log_cenario4_estacoes.txt", criar_cenario_limite_estacoes());
        executar_simulacao("5 - Alta Concorrencia (50 veiculos aleatorios)",
                           "log_cenario5_alta_concorrencia.txt", criar_cenario_alta_concorrencia());
    } else {
        std::cout << "Uso: ./simulador [1|2|3|4|5|todos]\n";
        return EXIT_FAILURE;
    }

    pthread_mutex_destroy(&mutex_estado);
    return EXIT_SUCCESS;
}
