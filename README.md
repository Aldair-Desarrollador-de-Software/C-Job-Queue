# Job Queue Service

Servicio de **cola de trabajos** escrito en **C++17**. Recibe tareas por una API REST, las ejecuta en segundo plano con varios hilos según su prioridad y muestra su estado en un panel web.

## Capturas de pantalla

<img width="1366" height="768" alt="Captura de pantalla (863)" src="https://github.com/user-attachments/assets/a50eccb4-2997-4bcd-be6c-e785a166c716" />

<img width="1366" height="768" alt="Captura de pantalla (864)" src="https://github.com/user-attachments/assets/bd79de9e-2802-4ace-8d7c-daea2168f554" />

<img width="1366" height="768" alt="Captura de pantalla (865)" src="https://github.com/user-attachments/assets/a38570c2-b598-4337-ac0b-e3352acb4782" />

<img width="1366" height="768" alt="Captura de pantalla (866)" src="https://github.com/user-attachments/assets/98b0b68f-c780-428e-8b18-8f09f04753aa" />

<img width="1366" height="768" alt="Captura de pantalla (867)" src="https://github.com/user-attachments/assets/03ae9917-e87b-4588-8311-3d8b9cb7eb64" />

<img width="1366" height="768" alt="Captura de pantalla (868)" src="https://github.com/user-attachments/assets/759553e7-df84-419c-a971-3b5fb0d190b4" />

## ¿Qué hace?

En lugar de que un programa se quede esperando a que termine una tarea, la envía a la cola y sigue con lo suyo. El servicio la ejecuta cuando hay un hilo libre y guarda el resultado para consultarlo después.

- **API REST** para crear, consultar, listar y cancelar trabajos
- **Varios hilos de trabajo** (4 por defecto)
- **Prioridades** de 1 a 5 (5 es la más alta); a igual prioridad, se atiende primero el que llegó antes
- **Reintentos automáticos** con espera creciente: 1 s, 2 s y 4 s
- **Persistencia en disco:** los trabajos pendientes sobreviven a un reinicio
- **Panel web** que se actualiza cada 2 segundos
- **Apagado ordenado:** con `Ctrl+C` termina lo que está en ejecución antes de salir

### Tipos de trabajo incluidos

| Tipo | Qué hace | Ejemplo de `payload` |
|---|---|---|
| `sleep` | Espera el tiempo indicado (0 a 60000 ms) | `{"ms": 3000}` |
| `hash_file` | Calcula el SHA-256 de un texto o de un archivo dentro de `data/files` | `{"text": "hola"}` o `{"path": "ejemplo.txt"}` |
| `flaky` | Falla N veces (0 a 10) y luego funciona, para probar los reintentos | `{"fail_times": 2}` |

## Instalación

No hace falta instalar librerías: vienen incluidas en `JobQueue/third_party/`. Solo se necesita Git, un compilador de C++17 y CMake 3.14 o superior.

Elige tu sistema operativo: [Windows](#windows) · [Linux](#linux) · [macOS](#macos)

### Windows

#### Opción A: con Embarcadero Dev-C++ (recomendada)

1. Instala [Embarcadero Dev-C++](https://github.com/Embarcadero/Dev-Cpp/releases) 6.x, que incluye el compilador.
2. Descarga el proyecto (botón **Code → Download ZIP**) y descomprímelo en una ruta sin espacios ni acentos, por ejemplo `C:\proyectos\`.
3. Entra en la carpeta `JobQueue` y haz doble clic en **`build_windows.bat`**. Genera `jobqueued.exe`.
4. Haz doble clic en **`run.bat`**. Inicia el servicio y abre el navegador.

También puedes abrir `JobQueue.dev` en Dev-C++ y pulsar `F11`; después abre <http://127.0.0.1:8080/>.

#### Opción B: con MinGW-w64 y CMake

Instala [Git](https://git-scm.com/download/win), [CMake](https://cmake.org/download/) y [MinGW-w64](https://winlibs.com) (versión con hilos **POSIX**), y agrégalos al `PATH`. Luego, en PowerShell:

```powershell
git clone https://github.com/Aldair-Desarrollador-de-Software/C-Job-Queue.git
cd C-Job-Queue\JobQueue
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build -j 4
.\build\jobqueued.exe
```

### Linux

1. Instala las herramientas según tu distribución:

```bash
# Ubuntu / Debian
sudo apt update && sudo apt install -y git g++ cmake make

# Fedora
sudo dnf install -y git gcc-c++ cmake make

# Arch
sudo pacman -S --needed git gcc cmake make
```

2. Descarga, compila y ejecuta:

```bash
git clone https://github.com/Aldair-Desarrollador-de-Software/C-Job-Queue.git
cd C-Job-Queue/JobQueue
cmake -S . -B build
cmake --build build -j 4
./build/jobqueued
```

### macOS

Requiere macOS 10.15 o superior.

1. Instala las herramientas de línea de comandos de Apple (incluyen Git y el compilador):

```bash
xcode-select --install
```

2. Instala CMake con [Homebrew](https://brew.sh):

```bash
brew install cmake
```

3. Descarga, compila y ejecuta:

```bash
git clone https://github.com/Aldair-Desarrollador-de-Software/C-Job-Queue.git
cd C-Job-Queue/JobQueue
cmake -S . -B build
cmake --build build -j 4
./build/jobqueued
```

## Uso

Con el servicio en marcha, abre <http://127.0.0.1:8080/> para usar el panel web. Para detenerlo, pulsa `Ctrl+C`.

Ejecuta el programa desde la carpeta `JobQueue`, porque las rutas `data/` son relativas a ella.

### Probar la API

Con el servicio abierto, usa otra terminal en la carpeta `JobQueue`:

```bash
# Linux, macOS o Git Bash
sh examples/demo.sh
```

```powershell
# Windows (PowerShell)
powershell -ExecutionPolicy Bypass -File examples\demo.ps1
```

### Rutas de la API

| Método y ruta | Descripción |
|---|---|
| `POST /jobs` | Crea un trabajo (`type`, `payload`, `priority`) |
| `GET /jobs/{id}` | Consulta estado y resultado |
| `GET /jobs?status=&limit=&offset=` | Lista los trabajos |
| `DELETE /jobs/{id}` | Cancela un trabajo que sigue en cola |
| `GET /stats` · `GET /health` | Contadores y estado del servicio |

Estados posibles: `queued`, `running`, `done`, `failed` y `cancelled`.

### Opciones de arranque

| Opción | Valor por defecto | Descripción |
|---|---|---|
| `--port` | `8080` | Puerto HTTP |
| `--workers` | `4` | Hilos de trabajo |
| `--max-retries` | `3` | Reintentos por trabajo |
| `--no-persistence` | desactivada | Trabaja solo en memoria |
| `--host` | `127.0.0.1` | Dirección de escucha |

Usa `--help` para ver todas. El servicio **no tiene autenticación**: no lo expongas con `--host 0.0.0.0` en redes que no sean de confianza.

## Pruebas

En Linux y macOS, después de compilar:

```bash
./build/jq_tests
```

En Windows: `.\build\jq_tests.exe` (CMake) o doble clic en `build_tests.bat`.

## Solución de problemas

| Problema | Solución |
|---|---|
| `'thread' is not a member of 'std'` | Tu MinGW usa hilos *win32*; instala la versión **POSIX** |
| `no se pudo enlazar 127.0.0.1:8080` | El puerto está ocupado; usa `--port 9090` |
| `filesystem: No such file` | El compilador es antiguo; usa GCC 9 o superior |

## Más información

- [Documentación técnica](JobQueue/README.md)
- [Decisiones de diseño](JobQueue/docs/DISENO.md)
