# Preguntas de seguimiento: respuestas breves

**1. Varias instancias.** La cola y el estado pasan a un almacen compartido (PostgreSQL con
`SELECT ... FOR UPDATE SKIP LOCKED`, o Redis/SQS/RabbitMQ). Cada worker "reclama" un trabajo con un
*lease* (`locked_until`) y lo renueva con latidos; si la instancia muere, el lease vence y otro lo
retoma. El orden prioridad+FIFO se mantiene con un indice `(status, priority DESC, seq)`. La
bitacora local se sustituye por la base de datos, y el id pasa a generarse en la base o como UUID.

**2. Ejecucion doble.** Con *lease* y reintentos el modelo es *at-least-once*: puede ocurrir (corte tras
ejecutar y antes de registrar `done`). Idempotencia: el cliente envia una `Idempotency-Key` y el
servidor devuelve el mismo id para claves repetidas (indice unico); los handlers usan claves de
deduplicacion en el destino (p. ej. `message-id` del correo) o escrituras *upsert*. Se registran
`attempts` para detectar repeticiones.

**3. 10 000 trabajos/s.** Hoy el cuello es el mutex unico y el `fflush` por transicion del journal
(3 escrituras por trabajo), y el parseo JSON/HTTP. Pasos: agrupar escrituras (*group commit*), particionar
la cola por prioridad/hash con un lock por particion, lecturas del panel desde una copia, HTTP con
`epoll` (Beast/asio) y *batch submit*. Medir antes con un perfilador y `perf`.

**4. Autenticacion y limites.** API keys (hash en el almacen) por cabecera `Authorization`, un
`client_id` por clave, *token bucket* por cliente en memoria (o Redis si hay varias instancias), 401/403/429
con `Retry-After`, TLS en un proxy inverso, y cuotas de trabajos en cola por cliente.

**5. Observabilidad.** Ya hay logs JSON por linea (`event`, `id`, `attempt`). Anadir: `request_id`
correlacionado, `/metrics` Prometheus (profundidad de cola por prioridad, latencia en cola y de
ejecucion en histogramas, reintentos, fallos por tipo), trazas OpenTelemetry y alertas sobre
antiguedad del trabajo mas viejo en cola.
