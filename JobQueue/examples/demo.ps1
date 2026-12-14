# Demo de la API con PowerShell. Con el servicio en marcha:  powershell -File examples\demo.ps1
$base = "http://127.0.0.1:8080"

function New-Job($type, $payload, $priority) {
  $body = @{ type = $type; payload = $payload; priority = $priority } | ConvertTo-Json -Depth 5
  Invoke-RestMethod -Method Post -Uri "$base/jobs" -ContentType "application/json" -Body $body
}

"== Creando trabajos =="
$a = New-Job "sleep"     @{ ms = 4000 }          2
$b = New-Job "sleep"     @{ ms = 4000 }          2
$c = New-Job "hash_file" @{ text = "hola" }      5
$d = New-Job "flaky"     @{ fail_times = 2 }     4
$e = New-Job "hash_file" @{ path = "ejemplo.txt" } 3
$a, $b, $c, $d, $e | Format-Table

"== Consultando uno =="
Invoke-RestMethod "$base/jobs/$($c.id)" | ConvertTo-Json -Depth 5

"== Cancelando uno en cola (puede dar 409 si ya empezo) =="
try { Invoke-RestMethod -Method Delete "$base/jobs/$($b.id)" | Select-Object id, status }
catch { "HTTP $($_.Exception.Response.StatusCode.value__): no se pudo cancelar" }

Start-Sleep -Seconds 2
"== Listado (queued) =="
(Invoke-RestMethod "$base/jobs?status=queued&limit=10").items | Select-Object id, type, priority, status
"== Estadisticas =="
Invoke-RestMethod "$base/stats" | ConvertTo-Json -Depth 5
