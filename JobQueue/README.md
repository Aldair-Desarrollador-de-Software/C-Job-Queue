# Job Queue Service

Servicio interno de cola de trabajos en **C++17**: API REST, pool de hilos con
prioridades, reintentos con espera exponencial, persistencia en disco y un panel
web que se actualiza solo.

```
 cliente HTTP / panel web
          │
   ┌──────▼───────┐   ┌────────────────────────────────────────┐
   │  ApiServer   │──▶│ JobManager                             │
   │ (cpp-httplib)│   │  cola de prioridad + backoff + workers │──▶ Journal (archivo)
   └──────────────┘   └───────────────┬────────────────────────┘
                                      ▼
                             JobTypeRegistry: sleep · hash_file · flaky
```

## 1. Compilar con Embarcadero Dev-C++ (Windows)

Requisito: Dev-C++ 6.x (trae GCC 9.2, que soporta C++17). **No hay que instalar
nada mas**: todas las librerias estan incluidas en `third_party/`.

Descomprime el ZIP en una ruta **sin espacios ni acentos** (p. ej. `C:\proyectos\JobQueue`).

### Opcion A (recomendada): abrir el proyecto

1. `Archivo > Abrir proyecto o archivo` (File > Open Project) y elige **`JobQueue.dev`**.
2. Comprueba el compilador: `Herramientas > Opciones del compilador` y arriba selecciona
   **TDM-GCC 9.2.0 64-bit Release** (o el conjunto "MinGW-w64" que tengas).
3. Compila y ejecuta con **`F11`** (`Ejecutar > Compilar y ejecutar`).
   La consola mostrara `Job Queue Service listo en http://127.0.0.1:8080/`.
4. Abre <http://127.0.0.1:8080/> en el navegador. Para detenerlo: **Ctrl+C** en la consola
   (apagado ordenado).

Si Dev-C++ no respeta la configuracion guardada en el `.dev`, ponla a mano en
`Proyecto > Opciones de proyecto`:

| Pestana | Campo | Valor |
|---|---|---|
| Parametros | Compilador C++ | `-std=c++17 -O2 -pthread` |
| Parametros | Linker | `-static -pthread -lws2_32 -lwsock32` |
| Directorios > Incluir | | `src` y `third_party` (rutas del proyecto) |

### Opcion B: script (sin abrir el IDE)

Doble clic en **`build_windows.bat`**. Localiza el g++ de Dev-C++ automaticamente y genera
`jobqueued.exe`. Luego doble clic en **`run.bat`** (arranca el servicio y abre el navegador).

### Opcion C: crear el proyecto desde cero en Dev-C++

`Archivo > Nuevo > Proyecto > Console Application > C++`, quita el `main.cpp` de ejemplo,
`Proyecto > Agregar al proyecto` y anade todos los `src\*.cpp`; luego aplica la tabla de arriba.

### Pruebas unitarias

Doble clic en **`build_tests.bat`** (compila Catch2: tarda unos minutos) o, si prefieres el IDE,
crea otro proyecto con `tests\*.cpp` + `src\*.cpp` **excepto** `src\main.cpp`, mismos parametros.

## 2. Compilar con CMake (Windows MinGW, Linux, macOS)

```bash
cmake -S . -B build
cmake --build build -j
./build/jq_tests            # pruebas
./build/jobqueued           # servicio (el panel se copia junto al ejecutable)
```
En Windows con MinGW: `cmake -S . -B build -G "MinGW Makefiles"`.

Sanitizers (Linux/macOS, GCC o Clang):
```bash
cmake -S . -B build-tsan -DJQ_TSAN=ON && cmake --build build-tsan -j && ./build-tsan/jq_tests
cmake -S . -B build-asan -DJQ_ASAN=ON && cmake --build build-asan -j && ./build-asan/jq_tests
```

## 3. Ejecutar

```
jobqueued.exe [--port 8080] [--workers 4] [--journal data\jobs.journal] ...
jobqueued.exe --help
```

| Opcion | Defecto | Descripcion |
|---|---|---|
| `--host` | `127.0.0.1` | Solo local. Usa `0.0.0.0` para exponerlo en la red (no hay autenticacion) |
| `--port` | `8080` | Puerto HTTP |
| `--workers` | `4` | Hilos del pool de trabajos |
| `--max-retries` | `3` | Reintentos tras el primer fallo (maximo 4 ejecuciones) |
| `--retry-base-ms` | `1000` | Espera = base × 2^(n-1): 1 s, 2 s, 4 s |
| `--journal` / `--no-persistence` | `data/jobs.journal` | Archivo de persistencia, o solo memoria |
| `--data-root` | `data/files` | Unica carpeta que `hash_file` puede leer |
| `--log-level` | `info` | `debug` muestra cada peticion HTTP |

**Apagado ordenado:** `Ctrl+C` / `SIGTERM` cierra el socket HTTP (no entran peticiones),
espera a que terminen los trabajos *en ejecucion* y sale. Los que seguian *en cola* quedan
guardados y se ejecutan en el siguiente arranque.

## 4. API REST

Prioridad: **5 = la mas alta, 1 = la mas baja** (por defecto 3). A igual prioridad, FIFO.
Los errores tienen la forma `{"error":{"code":"...","message":"..."}}`.

| Metodo y ruta | Descripcion | Respuestas |
|---|---|---|
| `POST /jobs` | `{"type","payload","priority"}` → `{"id","status":"queued"}` | 201, 400, 413, 429 (cola llena), 503 (apagandose) |
| `GET /jobs/{id}` | Estado y resultado | 200, 404 |
| `GET /jobs?status=&limit=&offset=` | Lista, mas recientes primero. `limit` 1–200 (50) | 200, 400 |
| `DELETE /jobs/{id}` | Cancela un trabajo en cola | 200, 404, 409 (ya no esta en cola) |
| `GET /stats` · `GET /health` | Contadores y salud | 200 / 503 |

Estados: `queued`, `running`, `done`, `failed`, `cancelled`.

| Tipo | Payload | Resultado |
|---|---|---|
| `sleep` | `{"ms": 0..60000}` | `{"slept_ms"}` |
| `hash_file` | `{"path": "archivo.txt"}` (dentro de `--data-root`) o `{"text": "..."}` | `{"sha256","bytes"}` |
| `flaky` | `{"fail_times": 0..10}` falla N veces y luego funciona (demuestra reintentos) | `{"succeeded_on_attempt"}` |

Ejemplos (PowerShell, sin problemas de comillas): `powershell -File examples\demo.ps1`.
Con curl en Windows, guarda el JSON en un archivo: `curl.exe -X POST localhost:8080/jobs -H "Content-Type: application/json" -d @job.json`.
En Linux/macOS/Git Bash: `sh examples/demo.sh`.

## 5. Estructura

```
src/            codigo del servicio (una responsabilidad por archivo)
  job_manager   cola, prioridad, workers, reintentos, recuperacion
  journal       persistencia append-only + compactacion atomica
  job_types     sleep / hash_file / flaky y su validacion
  api_server    traduccion HTTP <-> JobManager
  sha256, logger, config, main
web/index.html  panel (HTML + JS sin dependencias)
tests/          Catch2: unitarias, concurrencia, persistencia, apagado, API HTTP
docs/           DISENO.md (1 pagina) y ENTREVISTA.md
```

## 6. Solucion de problemas

* **`'thread' is not a member of 'std'` / `mutex`**: tu MinGW usa hilos *win32*. Ejecuta
  `g++ -v` y mira `Thread model`; debe decir `posix`. Descarga MinGW-w64 **con "POSIX threads"**
  (p. ej. de <https://winlibs.com>), y en Dev-C++ `Herramientas > Opciones del compilador >
  Agregar conjunto de compiladores` apuntando a su carpeta; luego selecciónalo.
* **`filesystem: No such file`**: el compilador es anterior a GCC 8; actualiza a GCC 9+.
* **`no se pudo enlazar 127.0.0.1:8080`**: puerto ocupado; usa `--port 9090`.
* **El panel devuelve JSON en vez de la pagina**: ejecuta desde la carpeta del proyecto o usa `--web-dir web`.
* **Falta `libstdc++-6.dll`** al ejecutar fuera del IDE: compila con `-static` (ya incluido en el `.dev` y los `.bat`).

## 7. Estado de verificacion

Pruebas ejecutadas en Linux (GCC 13): 27 casos / ~2600 aserciones, y repetidas sin
errores bajo **ThreadSanitizer** y **AddressSanitizer+UBSan**. Ademas se compilaron servicio y pruebas para
Windows con MinGW-w64 (hilos posix) y se hizo una prueba de humo real (API + persistencia + `SIGTERM`).
La ejecucion dentro del IDE Dev-C++ no se pudo probar en el entorno de desarrollo: si algo
falla en tu instalacion, revisa la seccion 6.
