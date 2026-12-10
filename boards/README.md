# Boards

Out-of-tree Zephyr boards (Zephyr finds them through `zephyr/module.yml`,
`board_root: .`). Layout: `boards/<vendor>/<board>/` with `board.yml`, `<board>.dts`,
`<board>_defconfig`, `Kconfig.<board>`.

M2 adds the board for our TinyRocket variant, written from the devicetree that
Chipyard generates for it (`riscv,pmpregions = <0x8>`, `CONFIG_PMP_SLOTS=8`).
