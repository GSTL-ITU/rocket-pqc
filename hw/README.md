# Hardware

```
hw/
├── chipyard/   submodule: GSTL-ITU/chipyard (fork of ucb-bar/chipyard 1.15.0)
└── configs/    our Chipyard configs (M2)
```

`hw/chipyard` is not checked out by `git submodule update --init` (`update = none` in
`.gitmodules`): Chipyard's full submodule set is many GB. M2 adds `make hw-setup`, which
checks it out with the submodules a Rocket simulation needs and runs Chipyard's
`build-setup.sh` (conda environment, toolchain collateral, CIRCT) in the `full` image.

The M2 config: `TinyRocketConfig` with `useUser = true` (U-mode; off in the stock
TinyRocket), `nPMPs = 8`, and a larger data scratchpad than the stock 16 KiB.
See [docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md#hardware-side-chipyard-rocket).
