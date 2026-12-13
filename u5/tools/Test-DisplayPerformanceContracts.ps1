[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$portHeaderPath = Join-Path $root 'u5\bsp\u5_lvgl_port.h'
$portSourcePath = Join-Path $root 'u5\bsp\u5_lvgl_port.c'
$runtimeSourcePath = Join-Path $root 'u5\rtos\u5_freertos_runtime.c'
$taskHeaderPath = Join-Path $root 'u5\rtos\u5_task_model.h'
$mainSourcePath = Join-Path $root 'u5\target\Core\Src\main.c'
$viewSourcePath = Join-Path $root 'u5\ui\lvgl_html_view.c'
$failures = [Collections.Generic.List[string]]::new()

function Require-Contract([bool]$Condition, [string]$Message) {
    if (-not $Condition) { $failures.Add($Message) }
}

$header = Get-Content -Raw -LiteralPath $portHeaderPath
$port = Get-Content -Raw -LiteralPath $portSourcePath
$runtime = Get-Content -Raw -LiteralPath $runtimeSourcePath
$taskHeader = Get-Content -Raw -LiteralPath $taskHeaderPath
$main = Get-Content -Raw -LiteralPath $mainSourcePath
$view = Get-Content -Raw -LiteralPath $viewSourcePath
$telemetryHeader = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\app\u5_runtime_telemetry.h')
$telemetrySource = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\app\u5_runtime_telemetry.c')
$lvglConfig = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\target\lv_conf.h')
$faceGeometry = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\ui\lvgl_face_view_model.c')
$targetCmake = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\target\CMakeLists.txt')
$simulatorCmake = Get-Content -Raw -LiteralPath (Join-Path $root 'u5\tools\ui-pixel-simulator\CMakeLists.txt')
$speedOption = 'target_compile_options(lvgl PRIVATE $<$<COMPILE_LANGUAGE:C>:-O3>)'
foreach ($cmakeSource in @($targetCmake, $simulatorCmake)) {
    Require-Contract ($cmakeSource.Contains('"LINKER:--wrap=_lv_draw_mask_cleanup"') -and
                     $cmakeSource.Contains('/ui/lvgl_circle_cache.c"')) `
        'Target and reference renderer must retain the same bounded circle cache across refreshes.'
    Require-Contract ($cmakeSource.Contains($speedOption)) `
        'Target and pixel simulator must both speed-optimize only the LVGL library C code.'
    Require-Contract ([regex]::Matches($cmakeSource, '-O3').Count -eq 2 -and
                     $cmakeSource -match 'set_source_files_properties\("[^"\r\n]*/ui/lvgl_sw_blend\.c"\s+PROPERTIES COMPILE_OPTIONS "-O3"\)') `
        'Only the LVGL library and exact product-owned blend kernel may use the speed option.'
    Require-Contract ($cmakeSource -notmatch '-Ofast|-ffast-math|-flto|CMAKE_C_FLAGS.*-O') `
        'LVGL timing repair must not add global optimization, fast-math or LTO.'
}
Require-Contract ($port -match 'g_display_driver\.draw_ctx_init\s*=\s*companion_u5_lvgl_sw_draw_ctx_init') `
    'Target must bind the byte-identical product-owned masked-blend hook.'
$pixelSource = Get-Content -Raw -LiteralPath (Join-Path $root 'u5/tools/ui-pixel-simulator/lvgl_pixel_simulator.c')
Require-Contract ($pixelSource -match 'display_driver\.draw_ctx_init\s*=\s*companion_u5_lvgl_sw_draw_ctx_init') `
    'Reference pixel renderer must bind the same masked-blend hook as the target.'

$cacheMatch = [regex]::Match($lvglConfig, '#define\s+LV_SHADOW_CACHE_SIZE\s+(\d+)\b')
$circleCacheMatch = [regex]::Match($lvglConfig, '#define\s+LV_CIRCLE_CACHE_SIZE\s+(\d+)\b')
Require-Contract ($circleCacheMatch.Success -and $circleCacheMatch.Groups[1].Value -eq '16') `
    'Circle-mask cache must retain the measured 16-radius working set without unbounded growth.'
Require-Contract ($lvglConfig -match '#define\s+LV_MEM_SIZE\s+\(128U\s*\*\s*1024U\)') `
    'Circle-mask caching must preserve the existing 128-KiB LVGL pool.'
Require-Contract $cacheMatch.Success 'Product LVGL shadow cache is not explicitly bounded.'
if ($cacheMatch.Success) {
    $cacheSize = [uint32]$cacheMatch.Groups[1].Value
    $radii = @([regex]::Matches($faceGeometry, '\.eye_radius\s*=\s*(\d+)U') |
        ForEach-Object { [uint32]$_.Groups[1].Value })
    Require-Contract ($radii.Count -gt 0) 'Eye-radius bounds are missing from the face geometry.'
    if ($radii.Count -gt 0) {
        $largestRadius = ($radii | Measure-Object -Maximum).Maximum
        # LVGL caches only when corner_size^2 < sizeof(sh_cache), not <=.
        Require-Contract ($cacheSize -gt (20 + $largestRadius)) `
            'Shadow cache cannot fit every eye corner under the upstream strict-fit check.'
    }
    Require-Contract ($cacheSize -gt 0 -and ([uint64]$cacheSize * $cacheSize) -le 4096) `
        'Shadow cache must remain static and use no more than 4096 bytes.'
}

Require-Contract ($taskHeader -match '#define\s+COMPANION_U5_UI_PERIOD_MS\s+10U') `
    'UI performance repair must preserve the 10-ms deadline/cadence.'

$lineMatch = [regex]::Match($header, '#define\s+COMPANION_U5_LVGL_DRAW_BUFFER_LINES\s+(\d+)U')
Require-Contract $lineMatch.Success 'LVGL draw-buffer line contract is not exported by u5_lvgl_port.h.'
if ($lineMatch.Success) {
    $lines = [uint32]$lineMatch.Groups[1].Value
    $pixels = 320 * $lines
    $bytes = 320 * $lines * 2
    Require-Contract ($lines -ge 100) "LVGL draw buffer is only $lines lines; the minimum is 100."
    Require-Contract ($bytes -le [uint16]::MaxValue) "LVGL draw buffer has $bytes RGB565 bytes; STM32U5 GPDMA byte count would overflow."
}
Require-Contract ($port -match 'lv_disp_draw_buf_init\(&g_draw_buffer,\s*g_draw_buffer_a,\s*NULL,\s*COMPANION_U5_LVGL_DRAW_BUFFER_PIXELS\)') `
    'LVGL registration does not use the bounded exported pixel-count contract.'
Require-Contract ($port -match 'companion_u5_lvgl_dma_wait_budget_ms') `
    'LVGL wait path does not use the transfer-time budget helper.'
Require-Contract ($header -match 'COMPANION_U5_LVGL_DMA_GUARD_MS\s+8U') `
    'LVGL DMA wait contract has no documented protocol guard margin.'
Require-Contract ($main -match 'byte_count\s*>\s*UINT16_MAX') `
    'SPI DMA start does not reject an RGB565 byte count that would truncate GPDMA BNDT.'
Require-Contract ($main -match 'companion_u5_lvgl_target_port_set_wait_hooks') `
    'Target LVGL port is not bound to a monotonic clock/yield wait hook.'
Require-Contract ($main -match 'companion_u5_lvgl_render_attribution_begin_cycle') `
    'UI task does not establish a bounded render-attribution cycle.'
Require-Contract ($main -match 'companion_u5_lvgl_render_attribution_record_flush') `
    'LCD flush start is not attributed to the current page and dirty cause.'
Require-Contract ($main -match 'companion_u5_lvgl_render_attribution_snapshot') `
    'Runtime JSONL does not snapshot the bounded render-attribution counters.'
Require-Contract ($telemetryHeader -match 'ui_view_update_calls' -and
                  $telemetryHeader -match 'lcd_flushes_by_page' -and
                  $telemetryHeader -match 'lcd_flushes_by_dirty') `
    'Runtime telemetry contract does not expose bounded UI attribution fields.'
Require-Contract ($telemetrySource -match 'ui_current_page' -and
                  $telemetrySource -match 'lcd_flushes_by_page' -and
                  $telemetrySource -match 'lcd_flushes_by_dirty') `
    'Runtime JSONL formatter does not publish bounded UI attribution fields.'
$detailIncrementStart = $view.IndexOf('if ((dirty & COMPANION_U5_LVGL_DIRTY_FULL) == 0U && f->page == COMPANION_U5_LVGL_PAGE_DETAIL)')
$gameIncrementStart = $view.IndexOf('if (dirty == COMPANION_U5_LVGL_DIRTY_GAME', $detailIncrementStart)
$detailIncrement = if ($detailIncrementStart -ge 0 -and $gameIncrementStart -gt $detailIncrementStart) {
    $view.Substring($detailIncrementStart, $gameIncrementStart - $detailIncrementStart)
} else {
    ''
}
Require-Contract ($view -match 'label_set_text_if_changed') `
    'Incremental detail rendering does not suppress unchanged LVGL label updates.'
Require-Contract ($detailIncrementStart -ge 0 -and $gameIncrementStart -gt $detailIncrementStart) `
    'Incremental detail-rendering branch could not be isolated for review.'
Require-Contract ($detailIncrement -notmatch 'lv_obj_invalidate\(o\(v->detail_body\)\)') `
    'Incremental detail rendering still invalidates the complete detail body.'

$animationStart = $view.IndexOf('bool companion_u5_lvgl_target_view_animate')
$animationEnd = $view.IndexOf('bool companion_u5_lvgl_target_view_take_event', $animationStart)
$animationBody = if ($animationStart -ge 0 -and $animationEnd -gt $animationStart) {
    $view.Substring($animationStart, $animationEnd - $animationStart)
} else {
    ''
}
Require-Contract ($animationBody.Length -gt 0) 'Face animation branch could not be isolated.'
Require-Contract ($animationBody -notmatch 'lv_obj_invalidate\(o\(v->(face_panel|screen)\)\)') `
    'Eye animation must not invalidate the unchanged full face panel or screen.'

$startIndex = $main.IndexOf('static bool start_local_display_dma')
$waitClockIndex = $main.IndexOf('static uint32_t read_local_display_wait_clock', $startIndex)
$startBody = if ($startIndex -ge 0 -and $waitClockIndex -gt $startIndex) {
    $main.Substring($startIndex, $waitClockIndex - $startIndex)
} else {
    ''
}
$dmaCallIndex = $startBody.IndexOf('HAL_SPI_Transmit_DMA')
$armIndex = $startBody.IndexOf('g_u5_lcd_dma_armed = true')
$stateIndex = $startBody.IndexOf('HAL_SPI_GetState(&hspi1)')
$disableDmaIndex = $startBody.IndexOf('HAL_NVIC_DisableIRQ(GPDMA1_Channel0_IRQn)')
$disableSpiIndex = $startBody.IndexOf('HAL_NVIC_DisableIRQ(SPI1_IRQn)')
$enableDmaIndex = $startBody.IndexOf('HAL_NVIC_EnableIRQ(GPDMA1_Channel0_IRQn)')
$enableSpiIndex = $startBody.IndexOf('HAL_NVIC_EnableIRQ(SPI1_IRQn)')
Require-Contract ($disableDmaIndex -ge 0 -and $disableDmaIndex -lt $dmaCallIndex) `
    'DMA NVIC must be masked before every SPI DMA start.'
Require-Contract ($disableSpiIndex -ge 0 -and $disableSpiIndex -lt $dmaCallIndex) `
    'SPI NVIC must be masked before every SPI DMA start.'
Require-Contract ($stateIndex -ge 0 -and $stateIndex -lt $armIndex -and
                  $startBody -match 'HAL_SPI_GetState\(&hspi1\)\s*!=\s*HAL_SPI_STATE_BUSY_TX') `
    'A DMA start may be armed only after HAL confirms the SPI handle is BUSY_TX.'
Require-Contract ($armIndex -ge 0 -and $enableDmaIndex -gt $armIndex -and $enableSpiIndex -gt $armIndex) `
    'Successful DMA start must arm ownership before restoring both NVIC lines.'
Require-Contract ($startBody -match 'recover_local_display_dma_start_failure') `
    'DMA start failure has no named transport/quarantine recovery path.'
Require-Contract ($main -match 'HAL_NVIC_DisableIRQ\(GPDMA1_Channel0_IRQn\)' -and
                  $main -match 'HAL_NVIC_EnableIRQ\(GPDMA1_Channel0_IRQn\)' -and
                  $main -match 'HAL_NVIC_DisableIRQ\(SPI1_IRQn\)' -and
                  $main -match 'HAL_NVIC_EnableIRQ\(SPI1_IRQn\)') `
    'DMA and SPI NVIC masking must have explicit paired disable/enable operations.'

$runtimeBody = $runtime.Substring($runtime.IndexOf('static void runtime_task'))
$stepIndex = $runtimeBody.IndexOf('if (!runtime->runtime_step')
$delayIndex = $runtimeBody.IndexOf('vTaskDelayUntil(&wake, pdMS_TO_TICKS(COMPANION_U5_RUNTIME_PERIOD_MS));')
Require-Contract ($stepIndex -ge 0 -and $delayIndex -ge 0 -and $delayIndex -lt $stepIndex) `
    'Runtime task performs its first acquisition before yielding one UI cadence.'

$runtimePriority = [regex]::Match($taskHeader, '#define\s+COMPANION_U5_RUNTIME_TASK_PRIORITY\s+(\d+)U')
$uiPriority = [regex]::Match($taskHeader, '#define\s+COMPANION_U5_UI_TASK_PRIORITY\s+(\d+)U')
Require-Contract ($runtimePriority.Success -and $uiPriority.Success) `
    'RTOS task-priority contracts are not exported by u5_task_model.h.'
if ($runtimePriority.Success -and $uiPriority.Success) {
    Require-Contract ([uint32]$uiPriority.Groups[1].Value -gt [uint32]$runtimePriority.Groups[1].Value) `
        'UI task priority must remain above the runtime I/O task priority.'
}
Require-Contract ($runtime -match 'xTaskCreateStatic\(runtime_task[\s\S]*?COMPANION_U5_RUNTIME_TASK_PRIORITY') `
    'Target runtime task creation does not use the exported runtime priority contract.'
Require-Contract ($runtime -match 'xTaskCreateStatic\(ui_task[\s\S]*?COMPANION_U5_UI_TASK_PRIORITY') `
    'Target UI task creation does not use the exported UI priority contract.'

$degradedRuntimeStart = $main.IndexOf('if (!companion_u5_freertos_runtime_start')
Require-Contract ($degradedRuntimeStart -ge 0) `
    'Target does not expose the scheduler-start failure containment path.'
if ($degradedRuntimeStart -ge 0) {
    $degradedRuntime = $main.Substring($degradedRuntimeStart, [Math]::Min(1400, $main.Length - $degradedRuntimeStart))
    Require-Contract ($degradedRuntime -match 'pre_scheduler_delay_ms\(COMPANION_U5_UI_PERIOD_MS\)') `
        'Scheduler-start failure containment must use the bounded pre-scheduler delay.'
    Require-Contract ($degradedRuntime -notmatch 'HAL_Delay\(COMPANION_U5_UI_PERIOD_MS\)') `
        'Scheduler-start failure containment must not depend on the DWT-derived HAL tick.'
}

if ($failures.Count -ne 0) {
    $output = @('Display performance contracts: FAIL') + @($failures | ForEach-Object { "- $_" })
    if ([string]::IsNullOrWhiteSpace($LogPath)) {
        $output | Write-Output
    } else {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
        $output | Tee-Object -FilePath $LogPath
    }
    exit 1
}

$output = 'Display performance contracts: PASS'
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    Write-Output $output
} else {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
    $output | Tee-Object -FilePath $LogPath
}
