# 📜 Contrat d'interface — v1

> Source de vérité partagée par l'API, le worker, la plateforme et la CI.
> À remplir **ensemble** en séquence 0, puis à valider dans l'issue « Contrat d'interface v1 »
> (template `📜 Contrat d'interface`). Toute modification ultérieure passe par une PR relue
> par les rôles concernés.
>
> Validé par : API ☑ · Worker ☐ · Plateforme ☐ · CI CI & Ops ☐ Ops ☑

## Ressources AWS (Floci)

| Élément | Valeur |
|---|---|
| Endpoint (dans le réseau Docker) | `http://floci:4566` |
| Région | `us-east-1` |
| Bucket S3 | `uploads` |
| Queue SQS | `jobs` |
| Dead-letter queue | `jobs-dlq`, `maxReceiveCount=3` (RedrivePolicy posée sur `jobs`) |
| Table DynamoDB | `results`, clé de partition `job_id` (type `S`), mode `PAY_PER_REQUEST` |
| Clé S3 d'un fichier | `<job_id>/<filename>` (`filename` passé par `secure_filename`, `fichier` si vide) |

## Message SQS (JSON, publié par l'API)

```json
{
  "job_id": "3f2b8c1e-9a4d-4e7b-8c21-5d6f7a8b9c0d",
  "bucket": "uploads",
  "key": "3f2b8c1e-9a4d-4e7b-8c21-5d6f7a8b9c0d/rapport.txt",
  "submitted_at": "2026-12-11T14:00:00+00:00"
}
```

- `job_id` : UUID v4 (36 caractères), généré par l'API.
- `submitted_at` : date ISO 8601 en UTC.
- Un seul message par fichier déposé. Le worker ne lit que `job_id`, `bucket` et `key`.

## Item DynamoDB (`results`)

| Attribut | Type | Écrit par | Remarque |
|---|---|---|---|
| `job_id` | S | API | clé de partition |
| `status` | S | API puis worker | valeurs possibles : `PENDING` (API), `DONE` ou `FAILED` (worker) |
| `filename` | S | API puis worker | nom du fichier déposé (dernière partie de la clé S3) |
| `submitted_at` | S | API | date ISO 8601 UTC du dépôt |
| `lines` | N | worker | nombre de lignes (`str.splitlines`), si `DONE` |
| `words` | N | worker | nombre de mots (`str.split`), si `DONE` |
| `bytes` | N | worker | taille en octets, si `DONE` |
| `sha256` | S | worker | empreinte SHA-256 hexadécimale du fichier, si `DONE` |
| `processed_at` | S | worker | date ISO 8601 UTC de fin de traitement |
| `error` | S | worker | message d'erreur, si `FAILED` (ex. « fichier introuvable ») |

## API HTTP (port 8000)

| Route | Requête | Réponses |
|---|---|---|
| `POST /upload` | `multipart/form-data`, champ `file` (10 Mo max) | `202 {"job_id": "<uuid>"}` · `400 {"error": ...}` si `file` manquant · `413` si fichier trop gros |
| `GET /status/<job_id>` | — | `200` avec l'item DynamoDB complet (nombres en entiers) · `404 {"error": ...}` si inconnu |
| `GET /healthz` | — | `200 {"status": "ok", "version": "<APP_VERSION>"}` si Floci répond (`head_bucket` sur `uploads`) · `503 {"status": "error"}` sinon |
| `GET /metrics` | — | `200`, format texte Prometheus |

Ordre dans `POST /upload` : 1. S3 (`put_object`) → 2. DynamoDB `PENDING` → 3. SQS (`send_message`) → 4. réponse `202`.

## Gestion des erreurs du worker

| Cas | Décision |
|---|---|
| Succès | item `status=DONE` avec `lines`, `words`, `bytes`, `sha256`, `filename`, `processed_at` ; message supprimé (`delete_message`) ; `jobs_processed_total` +1 |
| Fichier S3 absent | erreur définitive : item `status=FAILED` avec `error` ; message supprimé ; `jobs_failed_total` +1 |
| Message illisible | pas de suppression : visibilité remise à 0 pour un nouvel essai ; après 3 réceptions, SQS l'envoie dans `jobs-dlq` ; `jobs_failed_total` +1 |

Le worker ne plante jamais à cause d'un message. Sur `SIGTERM`, il termine le message en cours puis s'arrête (moins de 15 s).

## Métriques Prometheus

| Service | Port | Métriques |
|---|---|---|
| API | `8000` (`/metrics`) | `uploads_total` (Counter), `http_requests_total{route,code}` (Counter), `upload_bytes` (Histogram, de 100 o à 10 Mo) |
| Worker | `9100` (`/metrics`) | `jobs_processed_total` (Counter), `jobs_failed_total` (Counter), `job_processing_seconds` (Histogram) |

## Configuration commune

| Variable | Défaut |
|---|---|
| `AWS_ENDPOINT_URL` | `http://floci:4566` |
| `AWS_DEFAULT_REGION` | `us-east-1` |
| `AWS_ACCESS_KEY_ID` / `AWS_SECRET_ACCESS_KEY` | `test` / `test` (compose uniquement) |
| `BUCKET_NAME` | `uploads` |
| `QUEUE_NAME` | `jobs` (DLQ : `${QUEUE_NAME}-dlq`) |
| `TABLE_NAME` | `results` |
| `SECRETS_DIR` | `/run/secrets` |
| `APP_VERSION` (API) | `dev` (fixé au build par `ARG APP_VERSION`) |
| `METRICS_PORT` (worker) | `9100` |

**Secrets** : Docker secrets `aws_access_key_id` et `aws_secret_access_key` (mode Swarm), créés par `scripts/swarm-up.sh` et consommés par `init`, `api` et `worker`. Lecture dans `/run/secrets/<nom>`. S'ils sont absents (mode compose), repli sur les variables `AWS_ACCESS_KEY_ID` et `AWS_SECRET_ACCESS_KEY`.
