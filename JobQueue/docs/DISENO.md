# Decisiones de diseno (1 pagina)

**Arquitectura.** Cuatro capas con dependencias en un solo sentido: `ApiServer` (HTTP, sin logica de
negocio) → `JobManager` (cola, pool, reintentos) → `Journal` (persistencia) y `JobTypeRegistry`
(que hace cada tipo de trabajo). Anadir un tipo de trabajo es registrar una estructura con `validate` y
`run`; no se toca el manager. Todo se inyecta por constructor, lo que permite probar el manager sin
red y la API con un manager real en un puerto efimero.

**Concurrencia.** Un unico mutex protege todo el estado del manager; los handlers de usuario corren
**siempre fuera del lock**, asi que el lock solo cubre operaciones O(log n). Cola de listos = `std::set`
ordenado por `(prioridad desc, seq asc)`: da prioridad + FIFO y permite cancelar en O(log n) (un
`priority_queue` no permite borrar). Los reintentos viven en un `multimap` por instante de vencimiento;
los workers duermen con `condition_variable::wait_until` hasta el primer vencimiento, sin hilo temporizador
ni sleeps. Un unico lock elimina por construccion el riesgo de deadlock (el unico orden anidado es
manager → journal). **ASan encontro un use-after-free real** (pasar por referencia el nodo de `delayed_`
a `wait_until` mientras otro hilo lo borraba); esta corregido y cubierto por las suites bajo TSan/ASan.
`std::thread` + `join` en `shutdown()` (RAII en el destructor); `std::jthread` requiere GCC 10+ y el
Dev-C++ trae GCC 9.

**Reintentos.** 1 intento + 3 reintentos con espera 1 s, 2 s, 4 s (configurable, con tope). Los errores
`PermanentError` (p. ej. ruta prohibida) no se reintentan. Un trabajo esperando su reintento sigue
`queued` y es cancelable.

**Persistencia.** Bitacora append-only de snapshots JSON (una linea por transicion). Al arrancar: se
lee (ignorando la ultima linea truncada), `running → queued` (el intento se da por consumido; si ya agoto
los suyos pasa a `failed`) y se compacta de forma atomica (archivo temporal + rename). *Trade-off:*
es simple, legible y sin dependencias, pero no es transaccional ni hace `fsync` por escritura.

**Librerias (todas solo cabeceras, vendorizadas).** *cpp-httplib*: servidor HTTP embebido en un archivo,
suficiente para una API interna y sin dependencias de compilacion (Boost.Beast daria mas rendimiento y
control a costa de mucho mas codigo y tiempo de compilacion). *nlohmann/json*: parseo seguro y API
ergonomica; el coste de compilacion es aceptable. *Catch2 v2*: un archivo, funciona con el compilador
de Dev-C++. Se descarto SQLite para no anadir un binario/amalgama y porque el patron de acceso (append +
recuperar al inicio) no lo necesita. SHA-256 esta implementado a mano (verificado con vectores NIST).

**Seguridad y robustez.** `hash_file` solo lee dentro de `--data-root` (resuelve `..` y enlaces antes de
comparar). Escucha solo en `127.0.0.1` por defecto; cuerpo maximo 1 MB; `limit` acotado; cola con tope
(429). El handler de senal solo escribe un atomico; el apagado lo ejecuta el hilo principal.

**Con mas tiempo.** (1) Autenticacion por API key y limites por cliente (token bucket). (2) SQLite o
WAL con `fsync` configurable y recorte continuo del historial (hoy solo al arrancar). (3) Metricas
Prometheus (`/metrics`) y trace-id por peticion. (4) Cancelacion cooperativa de trabajos en ejecucion con
un token de cancelacion. (5) Backoff con jitter. (6) Indice por estado para listados O(limit) con
filtros dispersos. (7) CI con TSan/ASan en cada commit. (8) Para varias instancias: ver `ENTREVISTA.md`.
