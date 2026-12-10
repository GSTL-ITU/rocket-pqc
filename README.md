# rocket-pqc

Zephyr RTOS on a TinyRocket-class [Rocket](https://github.com/chipsalliance/rocket-chip)
core (RV32, M+U mode, PMP), built with [Chipyard](https://github.com/ucb-bar/chipyard), with:

1. the PQC algorithms ML-KEM and ML-DSA of [common-pqc-lib-riscv](https://github.com/GSTL-ITU/common-pqc-lib-riscv) running under Zephyr,
2. TLS on top of them,
3. isolation: the key and the crypto code in their own user-mode memory domain, enforced
   by the PMP; a user thread outside that domain faults when it touches the key.

It is the Rocket counterpart of [ibex-pqc](https://github.com/GSTL-ITU/ibex-pqc) and
[cva6-pqc](https://github.com/GSTL-ITU/cva6-pqc).

## 🟡 Current Status: M1 done on QEMU, M2 (Rocket hardware) next

| Milestone | Goal | Status |
|---|---|---|
| M0 | Docker image; `west build -b qemu_riscv32 app` | ✅ |
| M1 | User-mode isolation demo on QEMU (`ISOLATION TEST: PASS`) | ✅ |
| M2 | TinyRocket variant (U-mode, 8 PMPs, larger scratchpad), board port, M1 in RTL simulation | 🟡 next |
| M3+ | PQC library under Zephyr, then TLS, then FPGA | ⚪ |

Steps, acceptance and the expected UART output of every milestone: [docs/ROADMAP.md](docs/ROADMAP.md).

```
.
├── west.yml            west manifest: Zephyr v4.5.0 + mbedtls, tf-psa-crypto, picolibc
├── zephyr/module.yml   makes this repository a Zephyr module (boards/ is found by the build)
├── app/                the Zephyr application (M1: isolation test, PMP map)
├── boards/             out-of-tree Zephyr board for the Rocket core (M2)
├── hw/
│   ├── chipyard/       submodule: GSTL-ITU/chipyard (fork of ucb-bar/chipyard 1.15.0; rocket-chip comes with it)
│   └── configs/        our Chipyard configs (M2)
├── lib/
│   └── common-pqc-lib-riscv/  submodule: GSTL-ITU/common-pqc-lib-riscv (dev): ML-KEM, ML-DSA, ...
├── docker/Dockerfile   tool images: zephyr, full (= zephyr + Chipyard prerequisites)
├── .devcontainer/      VS Code Dev Containers: zephyr, full
├── Makefile            docker-build, shell, ws, build, run-qemu, check-qemu
└── docs/               ROADMAP.md (milestones), DEVELOPMENT.md (decisions, verified facts, pitfalls)
```

## Host requirements

Only Docker Engine is needed (and VS Code with the Dev Containers extension, if you
want the editor integration). Every other tool is in the images.

| Host | Notes |
|---|---|
| Linux x86-64 | Docker Engine ([install](https://docs.docker.com/engine/install/)); add yourself to the `docker` group. Fedora: SELinux is fine, the containers run with `label=disable`. |
| Windows | WSL2 with an Ubuntu distribution; Docker Engine inside WSL2 or Docker Desktop with the WSL2 backend. Clone the repository **inside** the WSL2 file system (`~/...`), not under `/mnt/c`, or builds are very slow. |
| macOS, Apple Silicon | Works through amd64 emulation (Docker Desktop), but slowly; the full image (Chipyard, Verilator) is not practical there. Chipyard supports only x86 Linux. |

| Image | Contents | RAM | Disk |
|---|---|---|---|
| `zephyr` | Zephyr SDK (RISC-V), west, QEMU | 4 GB | 4.7 GB (image 4.0 GB, 0.9 GB download; west workspace 0.7 GB) |
| `full` | `zephyr` + Miniforge; Chipyard environment and submodules on first `make hw-setup` | 16 GB (sbt uses an 8 GB JVM heap) | about 40 GB (estimate, measured in M2) |

## Getting the code

```sh
git clone git@github.com:GSTL-ITU/rocket-pqc.git
cd rocket-pqc
git submodule update --init lib/common-pqc-lib-riscv
```

Do not use `git clone --recursive` for Chipyard: it has dozens of nested submodules
(FireSim and others, many GB). `hw/chipyard` is marked `update = none` in `.gitmodules`
so that plain `git submodule update --init` skips it; `make hw-setup` (M2) checks it out
with only the submodules we need.

## First run

**VS Code:** open the folder, "Reopen in Container", pick **zephyr** (or **full** for
hardware work). The first start builds the image and runs `make ws` (west workspace).
Then, in the VS Code terminal:

```sh
make build        # west build -b qemu_riscv32 app
make run-qemu     # Ctrl-A x to quit
```

**Without VS Code:** the same targets from the host; each wraps its command in `docker run`.

```sh
make docker-build   # once: rocket-pqc-zephyr:latest
make ws             # west init + west update (Zephyr v4.5.0 and the modules)
make build
make check-qemu     # runs QEMU for 20 s; CHECK PASS if "ISOLATION TEST: PASS" appeared
make shell          # interactive shell in the image
```

| Target | What it does |
|---|---|
| `make docker-build` / `docker-build-full` | Build the `zephyr` / `full` image |
| `make shell` / `shell-full` | Interactive shell in that image |
| `make tool-versions` | Versions of west, CMake, GCC, QEMU, ... in the image |
| `make ws` | West workspace: `west init` once, then `west update` |
| `make build [BOARD=...]` | `west build` of `app/` into `build/<board>` |
| `make run-qemu` / `check-qemu` | Run in QEMU interactively / with a timeout and a check |

## Workspace and volumes

West, Zephyr's meta-tool, manages the Zephyr checkout. In the "T2" layout used here, this
repository holds the manifest (`west.yml`), and Zephyr and its modules are checked out
**next to** it, in the folder above. In the containers that folder is a Docker volume:

```
/workspace/              volume rocket-pqc-west: .west/, zephyr/, modules/
└── rocket-pqc/          this repository (bind mount of your clone)
```

| Volume | Mounted at | Contents |
|---|---|---|
| `rocket-pqc-west` | `/workspace` | West workspace (Zephyr, modules) |
| `rocket-pqc-ccache` | `~/.cache/ccache` | Compiler cache |
| `rocket-pqc-conda-envs` | `/opt/conda/envs` | Chipyard's conda environment (full) |
| `rocket-pqc-conda-pkgs` | `/opt/conda/pkgs` | conda package cache (full) |
| `rocket-pqc-coursier` | `~/.cache/coursier` | Scala dependencies (full) |

`docker volume rm rocket-pqc-west` starts the workspace over (then `make ws`).

Without Docker, clone into a folder of its own, because west puts `zephyr/` and
`modules/` next to the repository: `mkdir rocket-pqc-ws && cd rocket-pqc-ws && git clone ...
&& west init -l rocket-pqc && west update`, then use the targets with `ROCKET_PQC_CONTAINER=1`.

## Versions

| Component | Version | Set in |
|---|---|---|
| Zephyr | v4.5.0 | `west.yml` (the images read it from there) |
| Zephyr SDK | 1.0.1 | `SDK_VERSION` of that Zephyr release |
| Mbed TLS / TF-PSA-Crypto | 4.1.1 / 1.1.1 | Zephyr's `west.yml` |
| Chipyard | 1.15.0 (`GSTL-ITU/chipyard`) | submodule commit of `hw/chipyard` |
| common-pqc-lib-riscv | `dev` | submodule commit of `lib/common-pqc-lib-riscv` |
| Ubuntu (images) | 24.04 | `docker/Dockerfile` |

## License

Apache-2.0, see [LICENSE](LICENSE). The submodules and west projects keep their own licenses.
