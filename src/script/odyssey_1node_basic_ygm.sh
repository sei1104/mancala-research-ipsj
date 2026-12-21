#!/bin/sh

# ------ pjsub option ------ #
# PJM -L rscgrp=regular-o
# PJM -L node=1
# PJM --mpi proc=12
# PJM -L elapse=1:00:00
# PJM -g group1
# PJM -j

# ------ Program execution ------- #
mpiexec ./build/bin/basic_mancala_ygm 6 4 --metrics
