#!/usr/bin/env bash
# Chipyard setup for rocket-pqc, in the full image (make hw-setup). Takes a
# long time the first time (conda environment, Spike/libfesvr build, Scala
# compile); every step is skipped or quick when it is already done.
#
# The same as Chipyard's build-setup.sh with these differences:
#   - submodules without --full (no FireSim, FireMarshal, optional generators);
#   - the conda environment is installed from the pinned lean lockfile with
#     conda-lock directly. build-setup.sh step 1 instead re-solves the
#     lockfiles (and edits conda-reqs/chipyard-base.yaml) when the host glibc
#     is newer than the lockfile's sysroot (2.34), which Ubuntu 24.04's 2.39 is;
#   - the environment lives in /opt/conda/envs/chipyard (a named volume), not
#     in hw/chipyard/.conda-env; hw/env.sh activates it.
# Then build-setup.sh runs without its steps 1 and 2: toolchain collateral
# (Spike, libfesvr, PK, riscv-tests, libgloss), Scala precompile, CIRCT, cleanup.
# Arguments go to build-setup.sh, e.g. `-s 3` to skip a step that is done
# (make hw-setup HW_SETUP_ARGS="-s 3").

set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
CY=$ROOT/hw/chipyard
ENV_PREFIX=/opt/conda/envs/chipyard
LOCK_PREFIX=/opt/conda/envs/conda-lock
LOCKFILE=$CY/conda-reqs/conda-lock-reqs/conda-requirements-riscv-tools-linux-64-lean.conda-lock.yml

step() { printf '\n=== %s\n' "$*"; }

if [ ! -x /opt/conda/condabin/conda ]; then
    echo "hw/setup.sh: no conda here; run it in the full image (make hw-setup)" >&2
    exit 1
fi

step "1/4 hw/chipyard checkout (update = none in .gitmodules, so explicitly)"
git -C "$ROOT" -c submodule.hw/chipyard.update=checkout submodule update --init hw/chipyard
git -C "$CY" describe --tags --always

step "2/4 Chipyard submodules, without --full"
(cd "$CY" && ./scripts/init-submodules-no-riscv-tools.sh)

step "3/4 conda environment $ENV_PREFIX from $(basename "$LOCKFILE")"
# shellcheck disable=SC1091
source /opt/conda/etc/profile.d/conda.sh
if [ -d "$ENV_PREFIX/conda-meta" ]; then
    echo "already there (docker volume rm rocket-pqc-conda-envs to start over)"
else
    [ -x "$LOCK_PREFIX/bin/conda-lock" ] || conda create -y -p "$LOCK_PREFIX" -c conda-forge conda-lock
    "$LOCK_PREFIX/bin/conda-lock" install --conda "$CONDA_EXE" -p "$ENV_PREFIX" "$LOCKFILE"
fi

step "4/4 build-setup.sh riscv-tools --use-lean-conda -s 1 -s 2 $* (steps 3, 5, 10, 11)"
# shellcheck disable=SC1091
source "$ROOT/hw/env.sh"
(cd "$CY" && ./build-setup.sh riscv-tools --use-lean-conda -s 1 -s 2 "$@")

step "done: RISCV=$RISCV"
command -v java sbt verilator firtool dtc || true
