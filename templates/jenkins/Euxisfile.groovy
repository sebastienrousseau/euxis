// Jenkins shared-library step for euxis. Vendor this file into your
// shared library at vars/euxisScan.groovy and call from a declarative
// Pipeline on a Linux agent with curl, sha256sum and tar:
//
//   pipeline {
//     agent any
//     stages {
//       stage('Security audit') {
//         steps { euxisScan(mode: 'check', failOn: 'high') }
//       }
//     }
//   }
//
// The step downloads the static Linux binary from the GitHub release
// and checks its SHA-256. Exit codes follow
// docs/reference/exit-codes.md: 2 (advisory) marks the build UNSTABLE,
// any other non-zero code fails it.

def call(Map args = [:]) {
    withEnv([
        "EUXIS_MODE=${args.mode ?: 'check'}",
        "EUXIS_TARGET=${args.target ?: '.'}",
        "EUXIS_VERSION=${args.version ?: 'latest'}",
        "EUXIS_FAIL_ON=${args.failOn ?: 'high'}",
    ]) {
        // Single-quoted: the shell, not Groovy, expands the variables.
        int code = sh(returnStatus: true, script: '''
            set -eu
            case "$(uname -m)" in
              x86_64)  arch=amd64 ;;
              aarch64) arch=arm64 ;;
              *) echo "euxis: unsupported architecture $(uname -m)"; exit 1 ;;
            esac
            tag="$EUXIS_VERSION"
            if [ "$tag" = latest ]; then
              tag=$(curl -fsSL https://api.github.com/repos/sebastienrousseau/euxis/releases/latest |
                    sed -n 's/.*"tag_name": *"\\([^"]*\\)".*/\\1/p')
            fi
            archive="euxis-${tag}-linux-${arch}.tar.gz"
            base="https://github.com/sebastienrousseau/euxis/releases/download/${tag}"
            # Outside the workspace, so the archive's share/ is not scanned.
            dir=$(mktemp -d)
            (cd "$dir" &&
              curl -fsSLO "${base}/${archive}" &&
              curl -fsSLO "${base}/${archive}.sha256" &&
              sha256sum -c "${archive}.sha256" &&
              tar -xzf "$archive")
            euxis="$dir/euxis-${tag}-linux-${arch}"
            case "$EUXIS_MODE" in
              forensic) set -- review --forensic ;;
              triage|check|review) set -- "$EUXIS_MODE" ;;
              *) echo "euxis: mode must be triage, check, review or forensic"; exit 64 ;;
            esac
            "$euxis" "$@" "$EUXIS_TARGET" \
              --sarif euxis-results.sarif \
              --sbom euxis-sbom.cdx.json \
              --evidence euxis-evidence.tar.gz \
              --fail-on "$EUXIS_FAIL_ON"
        ''')

        archiveArtifacts artifacts: 'euxis-evidence.tar.gz,euxis-results.sarif,euxis-sbom.cdx.json',
                         allowEmptyArchive: true,
                         fingerprint: true

        if (code == 2) {
            unstable('euxis: advisory findings (exit 2)')
        } else if (code != 0) {
            error("euxis failed with exit code ${code}")
        }
    }
}
