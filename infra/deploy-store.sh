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

verify_store() {
  local base_url=$1 status
  verify_file "$base_url" / index.html
  verify_file "$base_url" /logo.svg logo.svg
  verify_file "$base_url" '/api/file?path=apps%2Findex.json' private/apps/index.json
  verify_file "$base_url" '/api/file?path=firmware%2Fmanifest.json' private/firmware/manifest.json

  status="$(curl --silent --show-error --max-time 30 --output /dev/null \
    --write-out '%{http_code}' "$base_url/private/apps/index.json")"
  if [[ "$status" != 404 ]]; then
    printf 'Expected direct access to /private/apps/index.json to return 404, got %s.\n' "$status" >&2
    return 1
  fi
}

verify_store "$deployment_url"
vercel promote "$deployment_url" --yes --non-interactive --scope "$team"
verify_store "$production_url"
