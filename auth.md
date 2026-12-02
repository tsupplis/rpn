| GitHub auth scheme | Access scope | Expiry | Renewal |
|---|---|---|---|
| GitHub App installation token | App permissions + selected repos | 1 hour | Automated by integration; app private key rotated separately |
| GitHub App user token | App permissions ∩ user access | 8 hours when expiring | Automatic if refresh implemented; refresh token valid 6 months |
| OAuth App token | User access + approved scopes | Long-lived, or 8 hours if enabled | Expiring tokens support refresh; otherwise reconnect as needed |
| Personal access token (PAT) | User permissions; fine-grained or classic scopes | Configurable; org policy may constrain | Manual replacement; no built-in refresh |
| SSH deploy key | One repo; read or read/write | No expiry | Manual or custom rotation |
| Actions GITHUB_TOKEN | Workflow repo + configured permissions | Job end or maximum lifetime | Automatically issued per job |
| Actions OIDC | External service's trust policy | Short-lived; provider-dependent | Automatically obtained during workflow |
