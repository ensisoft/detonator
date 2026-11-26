<?php
// upload.php

require_once __DIR__ . "/secret.php"; // load $API_TOKEN

// Allowed extensions (lowercase, no leading dot)
$allowedExtensions = ['wasm', 'js', 'version.txt', 'html', 'worker.js'];

// -------- AUTH --------
$apiKeyHeader = $_SERVER['HTTP_X_API_KEY'] ?? null;
if (!$apiKeyHeader || $apiKeyHeader !== $API_TOKEN) {
    http_response_code(401);
    echo "Unauthorized.";
    exit;
}

// -------- CONFIG --------
// Put uploads OUTSIDE the webroot if possible
$uploadRoot = realpath(__DIR__ . "/uploads"); // adjust as needed
if ($uploadRoot === false) {
    http_response_code(500);
    echo "Upload root not found.";
    exit;
}

// -------- VALIDATE PATH --------
$subdir   = $_GET['subdir']   ?? '';
$filename = $_GET['filename'] ?? '';

if ($subdir === '' || $filename === '') {
    http_response_code(400);
    echo "Missing 'subdir' or 'filename' parameter.";
    exit;
}

// Concatenate into one relative path
$relativePath = $subdir . '/' . $filename;

// Normalize: allow only safe characters
$relativePath = preg_replace('/[^a-zA-Z0-9._\/-]/', '_', $relativePath);

// Build target path
$targetPath = $uploadRoot . DIRECTORY_SEPARATOR . $relativePath;

// Make sure the resolved directory is inside uploadRoot
$realTargetDir = realpath(dirname($targetPath));
if ($realTargetDir === false) {
    // directory doesn't exist yet -> create it
    if (!mkdir(dirname($targetPath), 0777, true)) {
        http_response_code(500);
        echo "Failed to create target directory.";
        exit;
    }
    $realTargetDir = realpath(dirname($targetPath));
}

if ($realTargetDir === false || strpos($realTargetDir, $uploadRoot) !== 0) {
    http_response_code(400);
    echo "Invalid subdir/filename path.";
    exit;
}

// Check extension of the file
if ($filename !== "FILESYSTEM" && $filename !== "FILESYSTEM.js") {
    $ext = strtolower(pathinfo($filename, PATHINFO_EXTENSION));
    if ($ext === '' || !in_array($ext, $allowedExtensions, true)) {
        http_response_code(400);
        echo "File type not allowed. $filename ";
        exit;
    }
}

// -------- FILE UPLOAD --------
$in = fopen("php://input", "rb");
if (!$in) {
    http_response_code(500);
    echo "Failed to open input stream.";
    exit;
}

// Optional chunked upload: 'offset' is the byte position in the target file
// where this request's body is written. Without 'offset' the whole file is
// replaced by the request body (legacy behaviour).
//   offset=0  -> create/truncate the file and write the first chunk
//   offset=N  -> write the chunk at byte N of the existing file
$offsetParam = $_GET['offset'] ?? null;
$offset = null;
if ($offsetParam !== null) {
    if (!is_string($offsetParam) || !ctype_digit($offsetParam)) {
        http_response_code(400);
        echo "Invalid 'offset' parameter.";
        fclose($in);
        exit;
    }
    $offset = (int)$offsetParam;
}

if ($offset === null || $offset === 0) {
    $out = fopen($targetPath, "wb");
} else {
    if (!is_file($targetPath)) {
        http_response_code(409);
        echo "Cannot write chunk at offset $offset: file does not exist (upload offset 0 first).";
        fclose($in);
        exit;
    }
    if ($offset > filesize($targetPath)) {
        http_response_code(409);
        echo "Offset $offset is beyond the end of the file (" . filesize($targetPath) . " bytes).";
        fclose($in);
        exit;
    }
    // c+b: open for read/write without truncating
    $out = fopen($targetPath, "c+b");
    if ($out && fseek($out, $offset, SEEK_SET) !== 0) {
        fclose($out);
        $out = false;
    }
}

if (!$out) {
    http_response_code(500);
    echo "Failed to open output file.";
    fclose($in);
    exit;
}

$written = 0;
while (!feof($in)) {
    $buffer = fread($in, 8192);
    if ($buffer === false) break;
    $len = strlen($buffer);
    if ($len === 0) continue;
    if (fwrite($out, $buffer) !== $len) {
        fclose($in);
        fclose($out);
        http_response_code(500);
        echo "Failed to write to output file.";
        exit;
    }
    $written += $len;
}

fclose($in);
fclose($out);

http_response_code(201);
if ($offset === null) {
    echo "File uploaded successfully to '$relativePath'.";
} else {
    echo "Chunk of $written bytes written to '$relativePath' at offset $offset.";
}