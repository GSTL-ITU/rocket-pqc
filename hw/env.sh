# Chipyard's environment in the full image: `source hw/env.sh` (bash).
# Activates the conda environment that hw/setup.sh installs (JDK, sbt,
# Verilator, dtc, gcc, RISC-V tools). Its riscv-tools activation script sets
# RISCV=$CONDA_PREFIX/riscv-tools, which Chipyard's makefiles need and where
# build-setup.sh puts Spike, libfesvr and CIRCT.

# conda's activation scripts read unset variables: no `set -u` while they run
case $- in *u*) _rocket_pqc_nounset=1; set +u ;; *) _rocket_pqc_nounset= ;; esac
# shellcheck disable=SC1091
source /opt/conda/etc/profile.d/conda.sh
conda activate /opt/conda/envs/chipyard
[ -n "$_rocket_pqc_nounset" ] && set -u
unset _rocket_pqc_nounset

# Scala sources compiled into Chipyard's "chipyard" sbt project (needs the
# CHIPYARD_EXTRA_SCALA_DIRS hook of our Chipyard fork: build.sbt, common.mk)
export CHIPYARD_EXTRA_SCALA_DIRS
CHIPYARD_EXTRA_SCALA_DIRS=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/configs/src/main/scala

# The same for Chipyard's "chipyard_fpga" sbt project: configs that use the FPGA
# harnesses (CHIPYARD_FPGA_EXTRA_SCALA_DIRS hook of the fork)
export CHIPYARD_FPGA_EXTRA_SCALA_DIRS
CHIPYARD_FPGA_EXTRA_SCALA_DIRS=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/configs/fpga/src/main/scala
