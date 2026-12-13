# BrilloMonitor

[English](README.md) | **Español**

Controlador ultraligero de brillo por atajos globales de teclado para **Windows 10 y Windows 11** (`x64`, `ARM64` y `x86`), escrito en **C11 puro Win32 sin CRT (`/NODEFAULTLIB`)**.

Controla tanto **monitores externos físicos** mediante **DDC/CI** (`dxva2.dll`) como **pantallas integradas de laptops** (`\\.\LCD` vía `DeviceIoControl` con respaldo nativo `WMI`), consumiendo apenas **~64 KiB de RAM privada** y **0.00% de CPU** en reposo.

![Indicador OSD nativo](assets/osd.png)

---

## Características principales

- **Consumo mínimo al límite del kernel:** El demonio residente ocupa **~64 KiB** de *Private Working Set* (~808 KiB de *Commit*), `0` objetos GDI, `1` objeto USER, `0` escrituras a disco y `0%` de CPU mientras espera en el kernel.
- **Arquitectura dividida en dos roles (mismo ejecutable de 35 KB):**
  - **Residente permanente:** Solo registra los atajos en el hilo (`RegisterHotKey` sin ventana) y administra una cola circular *lock-free* en memoria compartida. Nunca carga `dxva2.dll`, `ole32.dll` ni recursos gráficos.
  - **Motor efímero (`-Motor`):** Se lanza únicamente durante una ráfaga de ajuste, dibuja el OSD en `< 0.4 ms`, agrupa (*burst coalescing*) pulsaciones rápidas sobre el bus I2C/DDC para no perder escalones ni bloquear el teclado, destruye el OSD a los `900 ms` y termina por completo a los `1.5 s` de inactividad.
- **Multi-monitor inteligente por cursor:** Detecta en qué pantalla está el puntero del mouse (`TargetMode=Cursor`) y ajusta ese monitor, reconectando automáticamente ante conexión/desconexión de pantallas o suspensión de energía.
- **Cero dependencias externas:** Importa exclusivamente `KERNEL32.dll`, `USER32.dll` y `GDI32.dll`. Funciona con doble clic en cualquier instalación limpia de Windows 10/11 sin `.NET` ni redistribuibles `vcruntime`.

---

## Comparativa de consumo (medido en Windows 11 x64)

| Implementación | Private Working Set | Working Set Total | Commit Size | Handles | GDI / USER | CPU en reposo |
|---|---:|---:|---:|---:|---:|---:|
| Script PowerShell + WinForms | ~48,000 KiB | 66,519 KiB | 66,959 KiB | 431 | >30 | 0.000 s |
| Ejecutable C# `.NET` (`/noconfig`) | 628 KiB | 2,424 KiB | 9,544 KiB | 198 | 0 / 2 | 0.000 s |
| **BrilloMonitor (C Win32 sin CRT)** | **64–68 KiB** | **128–132 KiB** | **808–844 KiB** | **52** | **0 / 1** | **0.000 s** |

---

## Métricas de velocidad y latencia (benchmarks reales en Windows 11 x64)

Medidas con cronómetro de alta precisión (`QueryPerformanceCounter`), `SendInput` y `GetProcessIoCounters`:

| Métrica | Resultado medido | Detalle |
|---|---:|---|
| **Arranque interno (entrada PE → atajos listos)** | **0.574 ms** | Mediana de 7 ejecuciones (`0.548 – 0.694 ms`) |
| **Arranque completo desde Windows (`CreateProcess`)** | **10.22 ms** | Mediana hasta ambos atajos registrados en el kernel |
| **Latencia de dibujo OSD en caliente (`WM_HOTKEY` → `GdiFlush`)** | **0.36 ms** (`359 µs`) | Mediana en 10 muestras (baja hasta `176 µs` en uso continuo) |
| **Latencia punta a punta con modificadores sostenidos (`SendInput` → OSD)** | **0.90 ms** (`899.5 µs`) | 8 de 10 muestras por debajo de `1 ms` |
| **Primer OSD en frío (lanzando el motor efímero)** | **10.3 – 27.0 ms** | Solo en la primera pulsación tras reposo |
| **Agrupación de ráfagas (*burst coalescing*)** | **20 teclas → 1 escritura** | 20 pulsaciones rápidas consolidadas en 1 sola escritura DDC/CI y 1 enumeración |
| **Fuga de memoria/recursos tras múltiples ráfagas** | **0 bytes / 0 handles** | Diferencia exacta `0` al volver al reposo tras 4+ ráfagas de 20 teclas |
| **Escrituras a disco (`GetProcessIoCounters`)** | **0 ops / 0 bytes** | Tanto en el residente como durante todo el ciclo del motor |
| **Tamaño del ejecutable compilado** | **35.0 KiB** (`x64`/`ARM64`) | `32.5 KiB` en `x86`; `82.6 KiB` el ZIP portable completo con las 3 arquitecturas |

---

## Uso rápido

| Atajo por defecto | Acción |
|---|---|
| `Ctrl + Alt + Win + 9` | Bajar brillo `10%` |
| `Ctrl + Alt + Win + 0` | Subir brillo `10%` |

1. **Probar sin instalar:** Ejecuta `IniciarBrilloHotkeys.vbs` (selecciona automáticamente el binario nativo `x64`, `arm64` o `x86` de tu CPU).
2. **Iniciar automáticamente con Windows:** Ejecuta `ActivarInicioConWindows.cmd`.
3. **Consultar estado, monitores detectados y memoria en vivo:** Ejecuta `EstadoBrilloHotkeys.cmd`.
4. **Detener o desinstalar del inicio:** Ejecuta `DetenerBrilloHotkeys.cmd` o `QuitarInicioConWindows.cmd`.

> **Nota para monitores de escritorio:** Verifica que la función **DDC/CI** esté activada en el menú físico (OSD) de tu monitor.

---

## Configuración (`config.ini`)

Puedes personalizar atajos, tamaño del salto y comportamiento editando `config.ini` (reinicia el proceso tras guardar):

```ini
[BrilloMonitor]
Step=10
HotkeyDown=Ctrl+Alt+Win+9
HotkeyUp=Ctrl+Alt+Win+0
ShowOSD=1
TargetMode=Cursor
EnableLog=0
```

- **`Step`**: Porcentaje por pulsación (`1` a `100`).
- **`HotkeyDown` / `HotkeyUp`**: Combinación de `Ctrl`, `Alt`, `Win`, `Shift` + tecla (`A-Z`, `0-9`, `F1-F24` o código virtual hexadecimal como `0x6D`).
- **`TargetMode`**:
  - `Cursor`: Ajusta la pantalla donde está el puntero del mouse (con respaldo automático).
  - `ExternalFirst`: Prioriza el monitor externo.
  - `All`: Ajusta todas las pantallas controlables a la vez.
- **`ShowOSD`**: `1` muestra el indicador nativo; `0` lo desactiva.
- **`EnableLog`**: `0` por defecto (cero escrituras a disco); `1` registra eventos en `hotkeys.log`.

---

## Línea de comandos (CLI)

```bat
BrilloMonitorHotkeys.exe -Status           :: Muestra PID, memoria, latencias y monitores detectados
BrilloMonitorHotkeys.exe -AdjustDelta +10  :: Sube 10% y espera confirmación del controlador
BrilloMonitorHotkeys.exe -AdjustDelta -10  :: Baja 10% y espera confirmación del controlador
BrilloMonitorHotkeys.exe -Stop             :: Drena operaciones en curso y cierra el residente
BrilloMonitorHotkeys.exe -Log              :: Inicia el residente con registro en disco habilitado
```

---

## Compilar desde el código fuente

La compilación es **100% determinista byte por byte** usando el toolchain portable **Zig `0.15.2`** (que provee `Clang`, `LLD`, compilador de recursos `rc` y definiciones Win32 sin instalar SDKs pesados):

1. Descarga [`zig-x86_64-windows-0.15.2.zip`](https://ziglang.org/download/) (`SHA-256: 3a0ed1e8799a2f8ce2a6e6290a9ff22e6906f8227865911fb7ddedc3cc14cb0c`).
2. Agrega `zig.exe` al `PATH` o define la variable de entorno `ZIG_EXE`.
3. Ejecuta:

```bat
CompilarBrilloHotkeys.cmd        :: Compila x64, x86 y arm64
CompilarBrilloHotkeys.cmd x64    :: Compila solo una arquitectura
```

El repositorio incluye también un flujo de **GitHub Actions** (`.github/workflows/build.yml`) que compila automáticamente las tres arquitecturas y genera `BrilloMonitor_Portable.zip` en cada push.

---

## Estructura del proyecto

```text
├── BrilloMonitorHotkeys.c       # Entrada sin CRT, residente de atajos, IPC y CLI
├── CompilarBrilloHotkeys.cmd    # Compilación reproducible para x64, x86 y arm64
├── config.ini                   # Configuración por defecto
├── src/
│   ├── brillo.h                 # Protocolo de memoria compartida y definiciones
│   ├── motor.c                  # Proceso efímero, coalescing de ráfagas e hilo I/O
│   ├── monitor.c                # Topología DisplayConfig, DDC/CI y \\.\LCD IOCTL
│   ├── panel.c                  # Respaldo COM/WMI en C puro para paneles integrados
│   ├── osd.c                    # Indicador visual Win32/GDI DPI-aware autodestructivo
│   ├── sistema.c                # Parser INI, consola/UTF-8, heap y utilidades Win32
│   ├── memoria.c                # Primitivas freestanding y cookie de seguridad PE
│   ├── division_x86.c           # Rutina auxiliar de división 64 bits solo para i686
│   ├── manifest.rc              # Recurso Win32
│   └── BrilloMonitor.manifest   # Manifiesto de compatibilidad Windows 10/11 y PerMonitorV2 DPI
└── .github/workflows/build.yml  # Compilación y empaquetado automático en GitHub Actions
```

## Licencia

Distribuido bajo la licencia [MIT](LICENSE).
