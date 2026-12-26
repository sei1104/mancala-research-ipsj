#!/bin/sh

# ------ pjsub option ------ #
# PJM -L rscgrp=regular-o
# PJM -L node=2
# PJM --mpi proc=24
# PJM -L elapse=1:00:00
# PJM -g group1
# PJM -j

# ------ Program execution ------- #
mpiexec ./build/bin/mancala_basic_ygm 6 4 --metrics
