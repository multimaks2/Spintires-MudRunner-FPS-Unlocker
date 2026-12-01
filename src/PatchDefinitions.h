#pragma once

#include <windows.h>
#include <stdint.h>

#define RUNTIME_PATCH_BYTE_COUNT 2
#define MOUSE_DELTA_PATCH_BYTE_COUNT 9
#define CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT 5
#define CAMERA_MOUSE_LEGACY_PATCH_BYTE_COUNT 16

struct RuntimePatchDefinition {
    uintptr_t rva;
    BYTE originalBytes[RUNTIME_PATCH_BYTE_COUNT];
    BYTE patchedBytes[RUNTIME_PATCH_BYTE_COUNT];
    const WCHAR* name;
};

struct MouseDeltaPatchDefinition {
    uintptr_t rva;
    BYTE originalBytes[MOUSE_DELTA_PATCH_BYTE_COUNT];
    BYTE patchedBytes[MOUSE_DELTA_PATCH_BYTE_COUNT];
    const WCHAR* name;
};

struct CameraMouseHookDefinition {
    uintptr_t callRva;
    uintptr_t mouseReaderRva;
    BYTE originalCallBytes[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT];
};

/* RVA 0x7DF25F: обход ожидания кадрового цикла, файл игры не меняется. */
static const RuntimePatchDefinition FRAME_PACING_PATCH = {
    0x7DF25F,
    { 0x76, 0x36 },
    { 0xEB, 0x36 },
    L"ожидание кадров"
};

/* RVA 0x7DEFB6: экспериментальный пропуск подмены малого шага кадра на 1/60. */
static const RuntimePatchDefinition SIMULATION_TIMESTEP_PATCH = {
    0x7DEFB6,
    { 0x77, 0x03 },
    { 0xEB, 0x03 },
    L"минимальный шаг симуляции"
};

/* RVA 0x7B9799: UI-патч убирает умножение мышиной дельты на шаг кадра. */
static const MouseDeltaPatchDefinition MOUSE_SENSITIVITY_PATCH = {
    0x7B9799,
    { 0xF3, 0x41, 0x0F, 0x59, 0xC0, 0xF3, 0x0F, 0x59, 0xCF },
    { 0xF3, 0x41, 0x0F, 0x10, 0xC0, 0xF3, 0x0F, 0x10, 0xCF },
    L"дельта мыши интерфейса"
};

/* Вызов мышиного считывателя в FUN_1406ab2f0; XMM15 содержит dt кадра. */
static const CameraMouseHookDefinition CAMERA_MOUSE_HOOK = {
    0x6AB3ED,
    0x847390,
    { 0xE8, 0x9E, 0xBF, 0x19, 0x00 }
};

/* Сигнатуры прежнего статического x3-патча для безопасного возврата к оригиналу. */
static const uintptr_t CAMERA_MOUSE_LEGACY_PATCH_RVA = 0x6AB404;
static const BYTE CAMERA_MOUSE_LEGACY_ORIGINAL_BYTES[CAMERA_MOUSE_LEGACY_PATCH_BYTE_COUNT] = {
    0xF3, 0x0F, 0x59, 0x3D, 0x90, 0x64, 0x3A, 0x00,
    0xF3, 0x0F, 0x59, 0x35, 0x88, 0x64, 0x3A, 0x00
};
static const BYTE CAMERA_MOUSE_LEGACY_PATCHED_BYTES[CAMERA_MOUSE_LEGACY_PATCH_BYTE_COUNT] = {
    0xF3, 0x0F, 0x59, 0x3D, 0xD4, 0x65, 0x3A, 0x00,
    0xF3, 0x0F, 0x59, 0x35, 0xCC, 0x65, 0x3A, 0x00
};

extern "C" const BYTE CameraMouseDeltaHookStart[];
extern "C" const BYTE CameraMouseDeltaHookEnd[];
extern "C" const BYTE CameraMouseOriginalCallSlot[];
