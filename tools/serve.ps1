# Startar en enkel lokal webbserver för installationssidan (docs/).
# Webbläsaren kan inte hämta manifest.json när sidan öppnas som fil (file://),
# men http://localhost räknas som säker och fungerar med Web Serial.
#   .\tools\serve.ps1          → öppna http://localhost:8080/
param([int]$Port = 8080)

$docs = Join-Path (Split-Path $PSScriptRoot -Parent) "docs"
$types = @{
    ".html" = "text/html; charset=utf-8"; ".json" = "application/json; charset=utf-8"
    ".js" = "text/javascript"; ".css" = "text/css"; ".bin" = "application/octet-stream"
    ".png" = "image/png"; ".svg" = "image/svg+xml"; ".ico" = "image/x-icon"
}

$listener = [System.Net.HttpListener]::new()
$listener.Prefixes.Add("http://localhost:$Port/")
$listener.Start()
Write-Host "Installationssidan: http://localhost:$Port/   (Ctrl+C för att stoppa)"
Start-Process "http://localhost:$Port/"

try {
    while ($listener.IsListening) {
        $ctx = $listener.GetContext()
        $rel = [Uri]::UnescapeDataString($ctx.Request.Url.AbsolutePath.TrimStart("/"))
        if ($rel -eq "" -or $rel.EndsWith("/")) { $rel += "index.html" }
        $path = [IO.Path]::GetFullPath((Join-Path $docs $rel))
        $res = $ctx.Response
        if ($path.StartsWith($docs) -and (Test-Path $path -PathType Leaf)) {
            $bytes = [IO.File]::ReadAllBytes($path)
            $ext = [IO.Path]::GetExtension($path).ToLower()
            $res.ContentType = if ($types[$ext]) { $types[$ext] } else { "application/octet-stream" }
            $res.Headers.Add("Cache-Control", "no-store")
            $res.ContentLength64 = $bytes.Length
            if ($ctx.Request.HttpMethod -ne "HEAD") { $res.OutputStream.Write($bytes, 0, $bytes.Length) }
            Write-Host "200 /$rel"
        } else {
            $res.StatusCode = 404
            Write-Host "404 /$rel"
        }
        $res.Close()
    }
} finally {
    $listener.Stop()
}
