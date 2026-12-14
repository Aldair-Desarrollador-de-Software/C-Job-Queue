# Dependencias de terceros (solo cabeceras, incluidas en el repositorio)

| Libreria | Version | Licencia | Para que |
|---|---|---|---|
| cpp-httplib (`httplib.h`) | 0.15.3 | MIT | Servidor HTTP embebido |
| nlohmann/json (`nlohmann/json.hpp`) | 3.11.3 | MIT | JSON |
| Catch2 (`catch.hpp`) | 2.13.10 | BSL-1.0 | Pruebas (solo en `tests/`) |

Se vendorizan para que compilar no requiera gestor de paquetes ni internet
(importante con Dev-C++). Justificacion de cada una en `docs/DISENO.md`.
