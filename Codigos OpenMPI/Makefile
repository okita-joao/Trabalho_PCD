MPICC  = mpicc
CFLAGS = -O2 -Wall -Wextra

TARGETS = mpi mpi_em

.PHONY: all clean

all: $(TARGETS)

mpi: mpi.c bfs_common.h
	$(MPICC) $(CFLAGS) mpi.c -o mpi

mpi_em: mpi_em.c bfs_common.h
	$(MPICC) $(CFLAGS) mpi_em.c -o mpi_em

clean:
	rm -f $(TARGETS)
