#!/bin/sh

#------ qsub option --------#
#PBS -q debug-c
#PBS -l select=1:mpiprocs="$1"
#PBS -l walltime=00:15:00
#PBS -W group_list=gc20
#PBS -j oe
#PBS -m abe
#------- Program execution -------#
cd /work/gc20/c20487/mancala-research-ipsj

mpirun build/bin/mancala_basic_ygm 2 1 --experiment miyabi-i-c --metrics
