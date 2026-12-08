/*

BFS paralelo com OpenMPI - Com exclusão mútua (operação atômica RMA por vértice)

1. Compilar
---- mpicc -O2 -Wall -Wextra mpi_em.c -o mpi_em ----

2. Rodar (no Linux / WSL; usar --oversubscribe se P > núcleos físicos)
---- mpirun -np 4 ./mpi_em grafo.csv 0 25 50 75 ----
ou compatível com OpenMP:
---- mpirun -np 4 ./mpi_em grafo.csv 4 0 25 50 75 ----

*/

#include "bfs_common.h"

#define PRE_CHECK 1

static int n = 0;
static int mpi_rank = 0;
static int mpi_size = 1;
static unsigned char *adj = NULL;
static unsigned char *local_known = NULL;
static int *local_visited = NULL;
static MPI_Win win;

/* Tenta reivindicar o vértice v com exclusão mútua via MPI_Compare_and_swap atômico.
 * Retorna 1 apenas para o único processo que conquistou v. */
static int reivindicar(int v)
{
#if PRE_CHECK
    if (local_known[v]) return 0;
    local_known[v] = 1;
#endif
    int owner = v % mpi_size;
    MPI_Aint disp = (MPI_Aint)(v / mpi_size);
    int one = 1;
    int zero = 0;
    int oldval = 1;

    MPI_Compare_and_swap(&one, &zero, &oldval, MPI_INT, owner, disp, win);
    MPI_Win_flush(owner, win);

    return (oldval == 0);
}

/* BFS local do processo MPI. Retorna quantos vértices o processo processou. */
static long bfs(int start)
{
    int *fila = malloc((size_t)n * sizeof(int));
    if (!fila) {
        fprintf(stderr, "Rank %d: sem memoria para fila.\n", mpi_rank);
        MPI_Abort(MPI_COMM_WORLD, 1);
    }

    int head = 0, tail = 0;
    long contagem = 0;

    if (reivindicar(start))
        fila[tail++] = start;

    while (head < tail) {
        int u = fila[head++];
        contagem++;
        const unsigned char *linha = adj + (size_t)u * n;
        for (int v = 0; v < n; v++) {
            if (linha[v] && reivindicar(v)) {
                fila[tail++] = v;
            }
        }
    }

    free(fila);
    return contagem;
}

static Resultado executar_paralelo(int local_n, const int *starts)
{
    Resultado m = { 0.0, 0, 0 };

    for (int r = 0; r < REPS; r++) {
        memset(local_visited, 0, (size_t)local_n * sizeof(int));
        memset(local_known, 0, (size_t)n);

        MPI_Barrier(MPI_COMM_WORLD);
        MPI_Win_lock_all(0, win);
        MPI_Barrier(MPI_COMM_WORLD);

        double t0 = MPI_Wtime();
        long local_total = bfs(starts[mpi_rank]);
        MPI_Barrier(MPI_COMM_WORLD);
        double t1 = MPI_Wtime();

        MPI_Win_unlock_all(win);

        long local_unicos = 0;
        for (int idx = 0; idx < local_n; idx++) {
            int v = idx * mpi_size + mpi_rank;
            if (v < n && local_visited[idx]) {
                local_unicos++;
            }
        }

        long rep_total = 0;
        long rep_unicos = 0;
        MPI_Reduce(&local_total, &rep_total, 1, MPI_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
        MPI_Reduce(&local_unicos, &rep_unicos, 1, MPI_LONG, MPI_SUM, 0, MPI_COMM_WORLD);

        if (mpi_rank == 0) {
            m.tempo += (t1 - t0);
            m.total += rep_total;
            m.unicos += rep_unicos;
        }
    }

    if (mpi_rank == 0) {
        m.tempo /= REPS;
        m.total /= REPS;
        m.unicos /= REPS;
    }
    return m;
}

int main(int argc, char **argv)
{
    iniciar_ambiente_mpi(&argc, &argv, &mpi_rank, &mpi_size);

    if (argc < 2) {
        if (mpi_rank == 0) {
            fprintf(stderr,
                    "Uso: mpirun -np <P> %s <grafo.csv> [P] <v0> <v1> ... <v(P-1)>\n",
                    argv[0]);
        }
        MPI_Finalize();
        return 1;
    }

    if (!carregar_e_distribuir_grafo(argv[1], mpi_rank, &n, &adj)) {
        MPI_Finalize();
        return 1;
    }

    int *starts = NULL;
    if (!parse_starts(argc, argv, mpi_rank, mpi_size, n, &starts)) {
        free(adj);
        MPI_Finalize();
        return 1;
    }

    int local_n = (n + mpi_size - 1) / mpi_size;
    MPI_Win_allocate((MPI_Aint)local_n * (MPI_Aint)sizeof(int), (int)sizeof(int),
                     MPI_INFO_NULL, MPI_COMM_WORLD, &local_visited, &win);
    local_known = malloc((size_t)n);
    if (!local_known) {
        fprintf(stderr, "Rank %d: sem memoria para local_known.\n", mpi_rank);
        MPI_Abort(MPI_COMM_WORLD, 1);
    }

    Resultado seq = { 0.0, 0, 0 };
    if (mpi_rank == 0) {
        seq = executar_sequencial(n, adj, starts[0]);
    }
    MPI_Barrier(MPI_COMM_WORLD);

    Resultado par = executar_paralelo(local_n, starts);

    if (mpi_rank == 0) {
        imprime_saida_mpi("=== BFS paralelo (OpenMPI, COM exclusao mutua: RMA atomico por vertice) ===",
                          argv[1], n, mpi_size, starts, seq, par, PRE_CHECK);
    }

    free(local_known);
    MPI_Win_free(&win);
    free(starts);
    free(adj);
    MPI_Finalize();
    return 0;
}
