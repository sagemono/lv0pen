# lv0pen

Source for the PlayStation 3 boot chain, isolated SPU modules and hypervisor, rebuilt with the original compilers to the original code.

| | Program | Matching |
|---|---|---|
| `lv0` | lv0 4.93 | 100% |
| `lv1` | lv1 4.93 (source only) | 4787 / 5819 |
| `lv0ldr` | bootldr 1.0.0 | 458 / 458 |
| `lv0ldr2` | lv0ldr.2 3.6.5 | 472 / 474 |
| `metldr` | metldr | 182 / 182 |
| `metldr2` | metldr.2 3.6.5 | 208 / 208 |
| `isoldr` | isoldr 4.93 | 273 / 273 |
| `lv1ldr` | lv1ldr 4.93 | 293 / 300 |
| `lv2ldr` | lv2ldr 4.93 | 258 / 259 |
| `appldr` | appldr 4.93 | 446 / 446 |
| `spp_verifier` | spp_verifier 4.93 | 139 / 141 |
| `spu_token_processor` | spu_token_processor 4.93 | 105 / 106 |
| `spu_utoken_processor` | spu_utoken_processor 4.93 | 73 / 75 |
| `spu_pkg_rvk_verifier` | spu_pkg_rvk_verifier 4.93 | 165 / 171 |
| `aim_spu_module` | aim_spu_module 4.93 | 40 / 41 |
| `manu_info_spu_module` | manu_info_spu_module 4.93 | 16 / 16 |
| `sc_iso` | sc_iso 4.93 | 307 / 335 |
| `sb_iso_spu_module` | sb_iso_spu_module 4.93 | 53 / 60 |
| `mc_iso_spu_module` | mc_iso_spu_module 4.93 | 40 / 45 |

No firmware is included. See [BUILDING.md](BUILDING.md) to build.

## License

GPL v3. `lv1ldr/zlib` is altered zlib 1.2.3 under its own license.
