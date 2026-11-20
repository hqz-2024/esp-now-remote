import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import os from "node:os";

const port = 49777;
const outputDir = os.tmpdir();
let uploadCount = 0;

const server = http.createServer((req, res) => {
  res.setHeader("Access-Control-Allow-Origin", "*");
  res.setHeader("Access-Control-Allow-Methods", "POST, OPTIONS");
  res.setHeader("Access-Control-Allow-Headers", "Content-Type");

  if (req.method === "OPTIONS") {
    res.writeHead(204);
    res.end();
    return;
  }

  if (req.method !== "POST") {
    res.writeHead(404);
    res.end("Not found");
    return;
  }

  const safeName = path.basename(req.url || "pcb-render.png");
  const outputPath = path.join(outputDir, safeName);
  const chunks = [];

  req.on("data", (chunk) => chunks.push(chunk));
  req.on("end", () => {
    const data = Buffer.concat(chunks);
    fs.writeFileSync(outputPath, data);
    res.writeHead(200, { "Content-Type": "application/json" });
    res.end(JSON.stringify({ ok: true, outputPath, size: data.length }));
    uploadCount += 1;
    if (uploadCount >= 2) {
      server.close(() => process.exit(0));
    }
  });
});

server.listen(port, "127.0.0.1", () => {
  process.stdout.write(`READY ${port}\n`);
});
