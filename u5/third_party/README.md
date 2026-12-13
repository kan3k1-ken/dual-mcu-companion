# U5 Third-Party Dependencies

Only exact, licensed and reproducible dependencies required by the U5 target
belong here. Each provisioned dependency must record upstream source, tag or
commit, version, license and content fingerprint.

Current frozen sources are MCUboot 2.4.0, LVGL 8.3.0 and ST X-CUBE-FREERTOS v1.6.0 with
`stm32-mw-freertos` commit
`d8c632a9478f66d41365680f8e3fd7c8e640747b` (FreeRTOS Kernel V11.2.0).
Training-project application code and the LVGL 8.2.0 port sample are references,
not product dependencies.

MCUboot 2.4.0 is pinned to upstream commit
`6d3b3d2c38ab20c242e5b9abb04d050086383eb2` under Apache-2.0. The selected
`bootutil`, TinyCrypt and `imgtool` sources share one release identity. Archive
and selected-path provenance are recorded in
`mcuboot-2.4.0/COMPANION_PROVENANCE.json`; upstream example private keys are
not vendored and product signing keys must remain outside this repository.
## U5 target dependencies

The release target contract is pinned to LVGL `8.3.0`, X-CUBE-FREERTOS
`v1.6.0`, and FreeRTOS Kernel `11.2.0` at ST middleware commit
`d8c632a9478f66d41365680f8e3fd7c8e640747b`. The required GCC
`ARM_CM33_NTZ/non_secure` port and licenses are part of the pinned dependency.

The checked-in files are the exact provenance fixtures available to this task;
the lifecycle provisioning gate owns completion of any missing upstream files.
The target CMake guard enables the runtime only when the complete public
FreeRTOS headers and portable source are present. The current fingerprints are:

LVGL 8.3.0 (`https://github.com/lvgl/lvgl/archive/refs/tags/v8.3.0.zip`):

- `lvgl.h`: `83d26c8e9a008d8387f907b45188a0628047ba49cadead1f5c4e97c67f3b1e9e`
- `LICENCE.txt`: `6a916130a36e83a79bb0dca6c6a7bfe60a67af7d118605e2b7b23bd5ad5c4eb0`
- `src/lv_conf_internal.h`: `38491cf6f5a6cea3c1d48c2364fbea74352970f6a0cb343e649ea45a0a95f174`
- `src/misc/lv_area.c`: `d39e0a7f88c26c4cb2f4ef5b46ebdb382a9cd8d3dfe428d2dd2cda0e31610b79`
- `src/core/lv_obj.c`: `6aeac92a60e00681e0c8baa26dbca6e7c3f168767a8599a5fb57bf9cc524e943`
- `src/hal/lv_hal_disp.c`: `a9f3c2e678e9372a2a187dceda1f8c2c3fa89aaef85691acb8e55bc201ae5319`
- `src/hal/lv_hal_indev.c`: `1cacaaf4933e0777ef8ef71578dc6680b4f7bea129cd3823224da99d609ac99d`
- `lv_conf_template.h`: `29d9b3a5e6f3c1bd747f9eb9bc553508274276f8542ed03368a29d6fbad15a6e`

FreeRTOS Kernel 11.2.0 (ST middleware commit
`d8c632a9478f66d41365680f8e3fd7c8e640747b`, X-CUBE-FREERTOS `v1.6.0`):

- `LICENSE.md`: `a426d8c9fac77c22e2a7ae9cccdae232eef49ba9609992719bc89735ae796054`
- `Source/LICENSE`: `508a77d2e7b51d98adeed32648ad124b7b30241a8e70b2e72c99f92d8e5874d1`
- `Source/tasks.c`: `11f05459fd6bf793b1c143ddd31dd5715ba16a3d6ecd32e334bc04dca07bfce1`
- `Source/queue.c`: `e1272abca8262bd3d845c3619c80d2d9f4fbeadf093305ad20b5fb8ff9acbf74`
- `Source/list.c`: `cdb65571d63cc6d1900c2d7a305f0d0a1ca8c41e1e82bf967ff6ee61b9af50f4`
- `Source/timers.c`: `d6dc2764d1c80b5ffdd6b6cd6387e481f6ab80a38493b8a34c577019cfb77dce`
- `Source/event_groups.c`: `09ea06076a2718d94e4b88d570c9581d38f2b65d14c6c004a417f369186a2b86`
- `Source/stream_buffer.c`: `7378f20a825cf45903743d235f8d8f4bc11bb8fee7d14be53ca3f646e9f26e76`
- `Source/include/FreeRTOS.h`: `7631c6e921ddbc3595f70d28480fe2de810578e99da8b05ee6257b608db57366`
- `Source/portable/GCC/ARM_CM33_NTZ/non_secure/port.c`: `ab8b921d50680355f2d8b4c32014891516e260e01d88c55d84b4a247a8701e99`
- `Source/portable/GCC/ARM_CM33_NTZ/non_secure/portasm.c`: `b3b28026fab9264dc8ffc54790692bda32e60999fd6525fb6a2112f9722aa7a2`
- `Source/portable/GCC/ARM_CM33_NTZ/non_secure/portasm.h`: `1ecce92b9aa4f323113c658d0f52d6ed25cded84a981cc23473ef90dadedd500`
- `Source/portable/GCC/ARM_CM33_NTZ/non_secure/portmacro.h`: `0422ace59c54b311601419c363ec0923f00725f50cffb7293caf4d0ad4b6d973`
- `Source/portable/MemMang/heap_4.c`: `f707e82261e7c108fbafab7daa9626ea39566f8d6e33f4f504cb83c8ec993b48`

No LVGL 8.2.0 or vendor application code is accepted.
