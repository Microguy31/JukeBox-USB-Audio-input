<?php
// =====================================================================
//  Choix de la source du jukebox, pour la page web : relais vers le
//  service jbi de la box (jbi_service.py, API locale 127.0.0.1:8099).
//  À poser à côté de la page (index_small.php), avec jbi_sources.js.
//
//    jbi.php                : état
//                             {"ok":true,"active":"spdif1","mode":"auto",
//                              "sources":[{"id":"mpd","label":"Musique","available":true,"on":false},…],
//                              "format":{"rate":44100,…},"module":{…},"mpd":"pause","camilladsp":{…}}
//    jbi.php?select=spdif1  : choisit la source (mpd, spdif1…3, analog1…4)
//    jbi.php?mode=manual    : mode du module (auto ou manual)
//    jbi.php?levels=1       : vumètre {"ok":true,"peak_db":[-12.5,-13.0]}
//
//  Sans le service (une machine sans module) : {"ok":false,"error":"jbi"},
//  et le sélecteur reste caché.
// =====================================================================
ini_set('display_errors', '0');   // jamais de message PHP au milieu du JSON

$JBI = 'http://127.0.0.1:8099/api/';

function out($body, $code = 200) {
    http_response_code($code);
    header('Content-Type: application/json');
    header('Cache-Control: no-store');
    echo is_string($body) ? $body : json_encode($body);
    exit;
}

if (isset($_GET['select']))     $url = $JBI . 'select?' . http_build_query(['source' => (string)$_GET['select']]);
elseif (isset($_GET['mode']))   $url = $JBI . 'mode?' . http_build_query(['mode' => (string)$_GET['mode']]);
elseif (isset($_GET['levels'])) $url = $JBI . 'levels';
else                            $url = $JBI . 'status';

$ctx = stream_context_create(['http' => ['timeout' => 3, 'ignore_errors' => true]]);
$body = @file_get_contents($url, false, $ctx);
if ($body === false || $body === '') out(['ok' => false, 'error' => 'jbi']);

// Code HTTP du service (400 : demande refusée, avec la raison dans "error")
$headers = function_exists('http_get_last_response_headers')
    ? (http_get_last_response_headers() ?? []) : ($http_response_header ?? []);
$code = 200;
if (isset($headers[0]) && preg_match('#^HTTP/\S+\s+(\d{3})#', $headers[0], $m)) $code = (int)$m[1];
out($body, $code);
