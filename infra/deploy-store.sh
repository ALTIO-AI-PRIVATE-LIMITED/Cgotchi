#!/usr/bin/env bash
set -euo pipefail

bundle="${CODEBUILD_SRC_DIR_Site:?Missing CodePipeline Site artifact}/store.tar.gz"
commit="${SOURCE_COMMIT:?Missing CodePipeline source commit}"
team=altio-ai-private-limiteds-projects
production_url=https://cgotchi-store-blush.vercel.app
workdir="$(mktemp -d)"
trap 'rm -rf "$workdir"' EXIT

cd "$workdir"
tar -xzf "$bundle"

deployment_json="$(vercel deploy --prod --skip-domain --yes --non-interactive --json --scope "$team" \
  --archive=tgz --meta "ciCommitSha=$commit")"
deployment_url="$(node --input-type=module -e '
  import { readFileSync } from "node:fs";

  try {
    const { deployment } = JSON.parse(readFileSync(0, "utf8"));
    process.stdout.write(typeof deployment?.url === "string" ? deployment.url : "");
  } catch {
    console.error("Vercel returned invalid deployment JSON.");
    process.exitCode = 1;
  }
' <<< "$deployment_json")"
if [[ ! "$deployment_url" =~ ^https://[a-z0-9-]+\.vercel\.app$ || "$deployment_url" == "$production_url" ]]; then
  printf 'Vercel did not return a staged deployment URL.\n' >&2
  exit 1
fi
printf 'Checking deployment %s for commit %s\n' "$deployment_url" "$commit"

verify_file() {
  local base_url=$1 route=$2 expected=$3
  printf 'Checking %s%s\n' "$base_url" "$route"
  if ! curl --fail --silent --show-error --compressed --retry 2 --max-time 30 \
    "$base_url$route" | cmp -s - "$expected"; then
    printf 'Response did not match %s.\n' "$expected" >&2
    return 1
  fi
}

verify_status() {
  local base_url=$1 route=$2 expected="$3 ${4:-}" actual
  actual="$(curl --silent --show-error --retry 2 --max-time 30 --output /dev/null \
    --write-out '%{http_code} %{redirect_url}' "$base_url$route")"
  if [[ "$actual" != "$expected" ]]; then
    printf 'Unexpected response from %s%s (expected %s, got %s).\n' \
      "$base_url" "$route" "$expected" "$actual" >&2
    return 1
  fi
}

verify_store() {
  local base_url=$1
  verify_file "$base_url" /sign-in.html public/sign-in.html
  verify_file "$base_url" /sign-in.js public/sign-in.js
  verify_file "$base_url" /logo.svg public/logo.svg
  verify_status "$base_url" / 302 "$base_url/sign-in.html"
  verify_status "$base_url" /index.html 302 "$base_url/sign-in.html"
  verify_status "$base_url" /app.js 401
  verify_status "$base_url" /app_info.json 401
  verify_status "$base_url" /covers/cheeko.go-abc.png 401
  verify_status "$base_url" '/api/site?asset=app_info.json' 401
  verify_status "$base_url" '/api/file?path=apps%2Findex.json' 401
  verify_status "$base_url" '/api/file?path=firmware%2Fmanifest.json' 401
  verify_status "$base_url" /api/auth/me 401
  verify_status "$base_url" /private/apps/index.json 404

  if ! curl --fail --silent --show-error --retry 2 --max-time 30 "$base_url/api/auth/config" | node -e '
    const config = JSON.parse(require("node:fs").readFileSync(0, "utf8"));
    if (!/^[\w-]+\.apps\.googleusercontent\.com$/.test(config.googleClientId) ||
        !/^[\w-]{43}$/.test(config.nonce)) process.exitCode = 1;
  '; then
    printf 'Google sign-in is unavailable on %s. Check the Vercel environment variables.\n' "$base_url" >&2
    return 1
  fi
}

verify_store "$deployment_url"
vercel promote "$deployment_url" --yes --non-interactive --scope "$team"
verify_store "$production_url"
