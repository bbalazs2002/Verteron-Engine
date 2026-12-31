#!/bin/sh
# Smoke test of the compiler service image: start it, compile the starter game through its HTTP API and
# check that a module comes back, that bad sources are refused and that the token is required.
# Usage: deploy/compiler-smoke.sh verteron-compiler:<version>
set -eu
image="$1"
name="verteron-compiler-smoke-$$"
secret="smoke-test-secret-0123456789abcdefghijklmnop"
# The Installer runs the service as its own user over a bind-mounted cache folder owned by that user: the
# smoke test does the same with an id the image does not know.
cache=$(mktemp -d)
uid=54321
cleanup() { docker rm -f "$name" > /dev/null 2>&1 || true; docker run --rm --user "$uid:$uid" -v "$cache:/c" --entrypoint sh "$image" -c 'rm -rf /c/* /c/.[!.]*' > /dev/null 2>&1 || true; rm -rf "$cache"; }
trap cleanup EXIT
chmod 0777 "$cache" # owned by the runner; the container's user writes into it like the installer's user would

docker run -d --name "$name" --user "$uid:$uid" -v "$cache:/cache" --read-only --tmpfs /tmp:size=512m,mode=1777 --security-opt no-new-privileges:true \
    --memory 1536m -e COMPILER_SECRET="$secret" -e DATABASE_URL=postgresql://must-not-be-used "$image" > /dev/null
for i in $(seq 1 60); do
    if docker exec "$name" node -e "fetch('http://127.0.0.1:2581/healthz').then(r=>process.exit(r.ok?0:1),()=>process.exit(1))"; then break; fi
    sleep 1
done
health=$(docker exec "$name" node -e "fetch('http://127.0.0.1:2581/healthz').then(r=>r.json()).then(j=>console.log(JSON.stringify(j)))")
echo "$health"
# The service must run on the pinned Node.js (server/.node-version), not on the one the emsdk image ships.
pin=$(cat "$(dirname "$0")/../server/.node-version")
echo "$health" | grep -q "\"node\":\"v$pin\"" || { echo "the compiler runs on the wrong Node.js (expected v$pin)"; exit 1; }
docker exec "$name" sh -c 'command -v tar' > /dev/null # the Installer backs up volumes with the image's tar

docker exec -e SECRET="$secret" "$name" node --input-type=module -e '
import { readFileSync } from "node:fs";
const post = (files, token = process.env.SECRET) => fetch("http://127.0.0.1:2581/compile", {
    method: "POST",
    headers: { "content-type": "application/json", authorization: "Bearer " + token },
    body: JSON.stringify({ files }),
});
const template = readFileSync("/opt/verteron/sdk/templates/game.cpp", "utf8");
const started = Date.now();
const ok = await (await post([{ path: "src/game.cpp", content: template }])).json();
console.log("starter:", ok.ok, ok.message, (Date.now() - started) + " ms");
if (!ok.ok || !ok.module) { console.log(ok.log); process.exit(1); }
const bytes = Buffer.from(ok.module, "base64");
if (bytes.readUInt32BE(0) !== 0x0061736d) { console.log("not a wasm module"); process.exit(1); }
const cached = await (await post([{ path: "src/game.cpp", content: template }])).json();
if (!cached.ok || !/1 cached/.test(cached.message)) { console.log("expected a cache hit:", cached.message); process.exit(1); }
const bad = await (await post([{ path: "src/game.cpp", content: "#include \"/etc/passwd\"\n" }])).json();
if (bad.ok || !/only project files/.test(bad.log)) { console.log("bad source accepted:", bad); process.exit(1); }
const broken = await (await post([{ path: "src/game.cpp", content: template.replace("++count;", "++count") }])).json();
if (broken.ok || broken.diagnostics[0]?.file !== "src/game.cpp") { console.log("expected a diagnostic in src/game.cpp:", broken); process.exit(1); }
if ((await post([], "wrong")).status !== 401) { console.log("token not checked"); process.exit(1); }
console.log("compiler smoke test passed");
'
test -n "$(ls -A "$cache")" || { echo "nothing was cached in the bind-mounted /cache"; exit 1; }
