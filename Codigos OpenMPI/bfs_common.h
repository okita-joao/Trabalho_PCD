#ifndef BFS_COMMON_H
#define BFS_COMMON_H

#define _POSIX_C_SOURCE 200809L
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REPS 5

/* Inicializa o ambiente MPI evitando a mensagem ruidosa do componente osc/ucx no Ubuntu/WSL. */
static void iniciar_ambiente_mpi(int *argc, char ***argv, int *rank, int *size)
{
    setenv("OMPI_MCA_osc", "^ucx", 0);
    MPI_Init(argc, argv);
    MPI_Comm_rank(MPI_COMM_WORLD, rank);
    MPI_Comm_size(MPI_COMM_WORLD, size);
}

typedef struct {
    double tempo;    // segundos
    long total;      // soma dos vértices processados
    long unicos;     // vértices distintos visitados
} Resultado;

/* Lê a matriz de adjacência (CSV de 0s e 1s) a partir de um arquivo no rank 0. */
static int ler_grafo_arquivo(const char *path, int *out_n, unsigned char **out_adj)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        perror("Erro ao abrir o arquivo");
        return 0;
    }

    char *line = NULL;
    size_t cap = 0;
    ssize_t len = getline(&line, &cap, f);
    if (len <= 0) {
        fprintf(stderr, "Arquivo vazio.\n");
        free(line);
        fclose(f);
        return 0;
    }

    int n = 0;
    for (ssize_t k = 0; k < len; k++) {
        if (line[k] == '0' || line[k] == '1') n++;
    }
    if (n <= 0) {
        fprintf(stderr, "Formato de grafo invalido na primeira linha.\n");
        free(line);
        fclose(f);
        return 0;
    }

    unsigned char *adj = malloc((size_t)n * n);
    if (!adj) {
        fprintf(stderr, "Sem memoria.\n");
        free(line);
        fclose(f);
        return 0;
    }

    rewind(f);
    for (int i = 0; i < n; i++) {
        len = getline(&line, &cap, f);
        if (len <= 0) {
            fprintf(stderr, "Faltam linhas (linha %d).\n", i);
            free(adj);
            free(line);
            fclose(f);
            return 0;
        }
        int j = 0;
        for (ssize_t k = 0; k < len; k++) {
            if ((line[k] == '0' || line[k] == '1') && j < n)
                adj[(size_t)i * n + j++] = (unsigned char)(line[k] - '0');
        }
        if (j != n) {
            fprintf(stderr, "Linha %d com %d colunas (esperado %d).\n", i, j, n);
            free(adj);
            free(line);
            fclose(f);
            return 0;
        }
    }

    free(line);
    fclose(f);
    *out_n = n;
    *out_adj = adj;
    return 1;
}

/* Carrega o grafo no rank 0 e distribui dimensão e matriz via MPI_Bcast. */
static int carregar_e_distribuir_grafo(const char *path, int rank, int *out_n, unsigned char **out_adj)
{
    int ok = 0;
    int n = 0;
    unsigned char *adj = NULL;

    if (rank == 0) {
        ok = ler_grafo_arquivo(path, &n, &adj);
    }

    MPI_Bcast(&ok, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (!ok) return 0;

    MPI_Bcast(&n, 1, MPI_INT, 0, MPI_COMM_WORLD);

    if (rank != 0) {
        adj = malloc((size_t)n * n);
        if (!adj) {
            fprintf(stderr, "Rank %d: sem memoria para matriz adj.\n", rank);
            MPI_Abort(MPI_COMM_WORLD, 1);
        }
    }

    MPI_Bcast(adj, n * n, MPI_UNSIGNED_CHAR, 0, MPI_COMM_WORLD);

    *out_n = n;
    *out_adj = adj;
    return 1;
}

/* Interpreta os argumentos CLI: aceita <grafo.csv> (aleatório), <grafo.csv> v0..v(P-1),
 * ou <grafo.csv> P v0..v(P-1) (compatível com OpenMP). */
static int parse_starts(int argc, char **argv, int rank, int size, int n, int **out_starts)
{
    int valid = 1;
    int *starts = malloc((size_t)size * sizeof(int));
    if (!starts) return 0;

    if (rank == 0) {
        if (argc == 2) {
            if (n < size) {
                fprintf(stderr, "O numero de processos (%d) nao pode ser maior que o numero de vertices (%d).\n",
                        size, n);
                valid = 0;
            } else {
                srand((unsigned int)time(NULL));
                for (int i = 0; i < size; i++) {
                    int num;
                    int dup;
                    do {
                        dup = 0;
                        num = rand() % n;
                        for (int j = 0; j < i; j++) {
                            if (starts[j] == num) {
                                dup = 1;
                                break;
                            }
                        }
                    } while (dup);
                    starts[i] = num;
                }
            }
        } else if (argc == 2 + size) {
            for (int i = 0; i < size; i++) {
                starts[i] = atoi(argv[2 + i]);
            }
        } else if (argc == 3 + size) {
            int req = atoi(argv[2]);
            if (req != size) {
                fprintf(stderr, "Foram passados %d processos no argumento, mas mpirun iniciou %d processos.\n",
                        req, size);
                valid = 0;
            } else {
                for (int i = 0; i < size; i++) {
                    starts[i] = atoi(argv[3 + i]);
                }
            }
        } else {
            fprintf(stderr,
                    "Uso:\n"
                    "  mpirun -np <P> %s <grafo.csv> <v0> <v1> ... <v(P-1)>\n"
                    "  mpirun -np <P> %s <grafo.csv> <P> <v0> <v1> ... <v(P-1)>\n"
                    "  mpirun -np <P> %s <grafo.csv>   (gera P vertices iniciais aleatorios)\n",
                    argv[0], argv[0], argv[0]);
            valid = 0;
        }

        if (valid) {
            for (int i = 0; i < size; i++) {
                if (starts[i] < 0 || starts[i] >= n) {
                    fprintf(stderr, "Vertice inicial %d invalido (grafo tem %d vertices: 0..%d).\n",
                            starts[i], n, n - 1);
                    valid = 0;
                    break;
                }
            }
        }
    }

    MPI_Bcast(&valid, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (!valid) {
        free(starts);
        return 0;
    }

    MPI_Bcast(starts, size, MPI_INT, 0, MPI_COMM_WORLD);
    *out_starts = starts;
    return 1;
}

/* BFS sequencial pura executada no rank 0 como baseline de referência. */
static Resultado executar_sequencial(int n, const unsigned char *adj, int start)
{
    unsigned char *visited = malloc((size_t)n);
    int *fila = malloc((size_t)n * sizeof(int));
    if (!visited || !fila) {
        fprintf(stderr, "Sem memoria para BFS sequencial.\n");
        MPI_Abort(MPI_COMM_WORLD, 1);
    }

    Resultado m = { 0.0, 0, 0 };

    for (int r = 0; r < REPS; r++) {
        memset(visited, 0, (size_t)n);
        int head = 0, tail = 0;
        long contagem = 0;

        double t0 = MPI_Wtime();
        visited[start] = 1;
        fila[tail++] = start;

        while (head < tail) {
            int u = fila[head++];
            contagem++;
            const unsigned char *linha = adj + (size_t)u * n;
            for (int v = 0; v < n; v++) {
                if (linha[v] && !visited[v]) {
                    visited[v] = 1;
                    fila[tail++] = v;
                }
            }
        }
        double t1 = MPI_Wtime();

        long unicos = 0;
        for (int i = 0; i < n; i++) unicos += visited[i];

        m.tempo += (t1 - t0);
        m.total += contagem;
        m.unicos += unicos;
    }

    m.tempo /= REPS;
    m.total /= REPS;
    m.unicos /= REPS;

    free(fila);
    free(visited);
    return m;
}

/* Imprime o resumo da execução no mesmo formato das implementações pthreads e OpenMP. */
static void imprime_saida_mpi(const char *titulo, const char *caminho, int n, int P,
                              const int *starts, Resultado seq, Resultado par, int pre_check)
{
    double speedup = seq.tempo / par.tempo;
    double eficiencia = speedup / P;

    printf("%s\n", titulo);
    if (pre_check >= 0) {
        printf("Grafo: %s (%d vertices) | Processos: %d | Repeticoes: %d | PRE_CHECK: %d\n",
               caminho, n, P, REPS, pre_check);
    } else {
        printf("Grafo: %s (%d vertices) | Processos: %d | Repeticoes: %d\n",
               caminho, n, P, REPS);
    }
    printf("Vertices iniciais:");
    for (int i = 0; i < P; i++) printf(" P%d=%d", i, starts[i]);
    printf("\n\n");

    printf("Sequencial (1 processo, inicio em %d):\n", starts[0]);
    printf("  Tempo:                  %.6f s\n", seq.tempo);
    printf("  Vertices visitados:     %ld\n\n", seq.unicos);

    printf("Paralelo (%d processos):\n", P);
    printf("  Tempo:                  %.6f s\n", par.tempo);
    printf("  Speedup:                %.4f\n", speedup);
    printf("  Eficiencia:             %.4f (%.2f%%)\n", eficiencia, eficiencia * 100.0);
    printf("  Vertices unicos:        %ld de %d\n", par.unicos, n);
    printf("  Vertices processados:   %ld (total somado dos processos)\n", par.total);
    printf("  Trabalho redundante:    %ld\n", par.total - par.unicos);
    printf("  Vertices/s (unicos):    %.2f\n", par.unicos / par.tempo);
    printf("  Vertices/s (processados): %.2f\n", par.total / par.tempo);
}

#endif
