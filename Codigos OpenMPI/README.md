# BFS Paralelo em OpenMPI (C)

Implementação em **OpenMPI (C)** da Busca em Largura (BFS) concorrente a partir de múltiplos vértices iniciais, equivalente às versões em `pthreads` e `OpenMP` do repositório.

## Arquivos

- `bfs_common.h`: leitura e distribuição do grafo (`MPI_Bcast`), parser de argumentos, BFS sequencial de referência e formatação de saída.
- `mpi.c`: versão **sem exclusão mútua** (`MPI_Get` + `MPI_Put` em janela RMA `MPI_Win_allocate`), permitindo condições de corrida e trabalho redundante.
- `mpi_em.c`: versão **com exclusão mútua por vértice** (`MPI_Compare_and_swap` atômico em janela RMA `MPI_Win_allocate`), garantindo que cada vértice seja reivindicado e processado por no máximo um processo (`Trabalho redundante = 0`).
- `Makefile`: automatiza a compilação com `mpicc`.

## Compilação (Linux / WSL)

```bash
make
```

Ou manualmente:

```bash
mpicc -O2 -Wall -Wextra mpi.c -o mpi
mpicc -O2 -Wall -Wextra mpi_em.c -o mpi_em
```

## Execução

Aceita os mesmos formatos de entrada das versões OpenMP e Pthreads:

1. Passando o grafo e os vértices iniciais diretamente:
```bash
mpirun -np 4 ./mpi "../Grafos/100vertices/grafo_100_0.8.csv" 0 25 50 75
mpirun -np 4 ./mpi_em "../Grafos/100vertices/grafo_100_0.8.csv" 0 25 50 75
```

2. Passando explicitamente o número de processos (compatível com a CLI de `Codigos OpenMP`):
```bash
mpirun -np 4 ./mpi "../Grafos/100vertices/grafo_100_0.8.csv" 4 0 25 50 75
```

3. Passando apenas o grafo (gera `P` vértices iniciais aleatórios distintos, como em `Codigos pthreads`):
```bash
mpirun -np 4 ./mpi "../Grafos/100vertices/grafo_100_0.8.csv"
```

> Em PCs/notebooks onde o número de processos `P` excede os núcleos físicos (ex.: `8` ou `16` processos em CPU de 4 núcleos), adicione `--oversubscribe`:
> ```bash
> mpirun --oversubscribe -np 8 ./mpi_em "../Grafos/5000vertices/grafo_5000_0.8.csv" 0 500 1000 1500 2000 2500 3000 3500
> ```
