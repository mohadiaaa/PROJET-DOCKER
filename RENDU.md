# 📝 Rendu de l'équipe

> Chaque section est rédigée par le(s) titulaire(s) du rôle, **dans une PR relue par un autre
> membre**. Réponses courtes et précises : 3 à 6 lignes, avec une commande ou un extrait de
> code quand c'est utile. Le post-mortem est rédigé ensemble.

**Équipe** : ULTRA · **Dépôt** : https://github.com/mohadiaaa/PROJET-DOCKER · **Release** : `v1.0.0`

---

## 1. Rôle API — @yodacly

**Q1.** Pourquoi `POST /upload` renvoie-t-il `202 Accepted` et pas `200 OK` ? Que doit faire le client ensuite ?

> Le traitement est asynchrone : l'API dépose le fichier, crée l'item `PENDING` et publie le job,
> mais le worker n'a pas encore calculé le résultat. `202 Accepted` signifie « demande acceptée,
> traitement en cours ». Le client garde le `job_id` renvoyé et interroge `GET /status/<job_id>`
> jusqu'à obtenir `DONE` (avec lines/words/bytes/sha256) ou `FAILED` (avec `error`).

**Q2.** Dans quel ordre l'API écrit-elle dans S3, DynamoDB et SQS ? Que se passerait-il si on envoyait le message SQS **avant** d'écrire `PENDING` ?

> Ordre : S3 (`put_object`) → DynamoDB (`put_item` `PENDING`) → SQS (`send_message`).
> Si le message partait avant l'item `PENDING`, le worker pourrait finir et écrire `DONE` avant que
> l'API n'écrive `PENDING` : le `put_item` de l'API écraserait alors `DONE`, et le job resterait
> `PENDING` pour toujours. Le client pourrait aussi recevoir un 404 sur `/status` pour un job réel.

**Q3.** Comment l'API obtient-elle ses identifiants AWS en compose, puis en Swarm ? Pourquoi garder un « repli » sur les variables d'environnement ?

> `read_secret()` lit d'abord le fichier `/run/secrets/aws_access_key_id` (Docker secret, en Swarm),
> sinon la variable d'environnement `AWS_ACCESS_KEY_ID` (en compose : `x-aws-env` de compose.yml).
> Le repli permet d'utiliser la même image partout : en compose et en CI (pas de secrets hors Swarm),
> et dans les tests unitaires (moto), sans changer le code.

**Q4.** Comparez `docker history` de votre image avant / après le multi-stage. Qu'est-ce qui a disparu de l'image finale, et pourquoi la taille ne baisse-t-elle pas autant qu'espéré ?

> `docker image ls` : 1,75 Go (463 Mo compressés) avant → 264 Mo (68,7 Mo compressés) après.
> Disparus de l'image finale : le stage `builder`, les outils de build et le cache pip (`--no-cache-dir`) ;
> il ne reste que le venv `/opt/venv` et `app.py`, et l'image tourne en `USER 10001`.
> Mais le gros du gain vient du passage de l'image `python` complète à `python:3.12-slim`. Le multi-stage seul
> gagne peu : la couche des dépendances passe de 79,2 Mo (`pip install`) à 61,1 Mo (venv copié), car
> boto3/botocore, Flask et gunicorn restent nécessaires à l'exécution.

## 2. Rôle Worker — @muadhbenbella-gif

**Q1.** Que se passe-t-il si le worker plante **entre** `receive_message` et `delete_message` ? Le fichier est-il perdu ? Peut-il être traité deux fois ?

> Le message n'est pas supprimé : après le visibility timeout, SQS le rend de nouveau visible
> et un worker le reprend. Le fichier n'est pas perdu (il reste dans S3).
> Oui, il peut être traité deux fois (SQS garantit « au moins une fois »). Ce n'est pas grave ici :
> le traitement est idempotent (`update_item SET` réécrit les mêmes valeurs). Après 3 réceptions, il part en DLQ.

**Q2.** Quelle différence faites-vous entre une erreur « définitive » (→ `FAILED`) et une erreur « passagère » (→ retry puis DLQ) ? Donnez un exemple de chaque.

> Définitive : le job ne réussira jamais, inutile de réessayer. Ex. : fichier absent de S3
> (`NoSuchKey`) → `PermanentError` → item `FAILED` avec `error`, puis message supprimé.
> Passagère : le problème peut disparaître. Ex. : Floci indisponible ou timeout réseau →
> `change_message_visibility(0)` → nouvel essai ; après 3 réceptions (`maxReceiveCount=3`), le message va dans `jobs-dlq`.

**Q3.** Pourquoi un long polling (`WaitTimeSeconds=10`) plutôt qu'une boucle `receive_message` + `sleep(1)` ?

> Avec `WaitTimeSeconds=10`, SQS garde la requête ouverte jusqu'à 10 s et répond dès qu'un message
> arrive : pas de latence ajoutée et beaucoup moins de requêtes vides.
> Avec `receive_message` + `sleep(1)`, on fait une requête par seconde même quand la file est vide
> (coût et charge sur AWS) et on ajoute jusqu'à 1 s de latence à chaque job.

**Q4.** Avec 2 replicas du worker en Swarm, comment SQS évite-t-il qu'un même message soit traité par les deux en même temps ? Montrez-le avec une requête PromQL.

> Quand un worker reçoit un message, SQS le rend invisible aux autres consommateurs (visibility timeout)
> jusqu'à sa suppression : l'autre replica ne peut pas le recevoir en même temps.
> Preuve en Swarm sous `load.sh` : `sum by (instance) (jobs_processed_total)` donnait 197 pour
> `10.0.2.6:9100` et 204 pour `10.0.2.7:9100` : les deux replicas se partagent les jobs, chacun compté une seule fois.

## 3. Rôle Plateforme — @electra04

**Q1.** Pourquoi le worker n'est-il **pas** sur le réseau `front` ? Quel risque concret cela évite-t-il ?

> Le worker n'a besoin que de Floci (S3, SQS, DynamoDB), qui est sur `back` ; il ne reçoit aucune
> requête des clients. Hors de `front`, il n'est joignable ni depuis l'extérieur ni depuis Grafana.
> Risque évité : exposer une surface d'attaque inutile (port 9100, accès indirect aux identifiants AWS
> et aux données) ; si un service du réseau `front` est compromis, il ne peut pas atteindre le worker.

**Q2.** Named volume ou bind mount : lequel avez-vous utilisé pour quoi, et pourquoi ?

> Named volumes (`floci-data`, `prometheus-data`, `grafana-data`) pour les données à conserver :
> gérés par Docker, sans chemin ni droits liés à la machine, ils survivent à `docker compose down`.
> Bind mounts en lecture seule (`:ro`) pour la configuration versionnée (`infra/init`, `prometheus.yml`,
> provisioning Grafana) : une modification dans le dépôt est vue immédiatement. En Swarm, ces fichiers passent par `configs:`.

**Q3.** Pourquoi `docker stack deploy` a-t-il besoin d'une registry, alors que `docker compose` non ?

> `docker stack deploy` ignore `build:` : chaque nœud du Swarm doit télécharger l'image par son nom.
> Il faut donc une registry accessible par tous les nœuds (ici `localhost:5000`, remplie par `swarm-up.sh`).
> `docker compose` construit l'image localement sur la seule machine qui l'exécute : pas besoin de registry.

**Q4.** Les Docker secrets n'existent qu'en mode Swarm. Où se trouve le secret dans le conteneur, et en quoi est-ce mieux qu'une variable d'environnement ?

> Le secret est monté dans `/run/secrets/<nom>` (vérifié : `ls -l /run/secrets` montre `aws_access_key_id`
> et `aws_secret_access_key`, en lecture seule). C'est un tmpfs en mémoire, donné seulement aux services qui le
> déclarent, et stocké chiffré dans le Raft du Swarm. Une variable d'environnement, elle, apparaît dans
> `docker inspect`, dans `/proc/<pid>/environ`, parfois dans les logs, et elle est héritée par tous les processus enfants.

## 4. Rôle CI & Ops — @mohadiaaa

**Q1.** Pourquoi scanner l'image **avant** de la pousser sur GHCR, et pas après ?

> Une image poussée sur GHCR est publiée : elle peut être téléchargée et déployée (`latest`) avant
> qu'on découvre la faille. En scannant le tarball dans la CI (job `scan`) avant `push`, une image avec une
> vulnérabilité CRITICAL corrigeable n'est jamais publiée : `push` dépend de `e2e`, qui dépend de `scan`.

**Q2.** Pourquoi la protection de `main` exige-t-elle le job `ci-ok` plutôt que directement `e2e` ? (Indice : que vaut un job *sauté* pour GitHub ?)

> Un job sauté (`skipped`, par exemple parce qu'un job dont il dépend a échoué) compte comme réussi pour
> la protection de branche : exiger `e2e` directement laisserait passer une PR dont le lint ou le build a échoué.
> `ci-ok` tourne toujours (`if: always()`) et vérifie explicitement le résultat de chaque job ; c'est aussi
> un nom unique et stable, alors que les jobs en matrice ont des noms qui changent (`build (api)`…).

**Q3.** Pourquoi Prometheus utilise-t-il `tasks.api` en Swarm et pas `api` ?

> En Swarm, le nom `api` pointe vers une IP virtuelle (VIP) qui répartit les requêtes : Prometheus
> tomberait à chaque scrape sur un replica au hasard et ne verrait qu'une seule cible.
> `tasks.api` renvoie une IP par tâche (DNS round robin) : `dns_sd_configs` crée une cible par replica,
> d'où deux cibles `api` et deux cibles `worker` dans `/targets`.

**Q4.** Collez une capture (ou la requête PromQL) du panel Grafana le plus utile pendant `./scripts/load.sh`, et expliquez ce qu'il montre.

> Requête : `sum by (instance) (rate(jobs_processed_total[1m]))` (vue dans Prometheus → Graph pendant
> `./scripts/load.sh` en Swarm). On voit deux courbes, une par replica du worker (`10.0.2.6:9100` et
> `10.0.2.7:9100`), qui montent ensemble à chaque charge : les jobs sont répartis à parts presque égales.
> (Dans Grafana, les requêtes passaient en interne mais le relais des ports du Codespace renvoyait une erreur 400.)

## 5. Questions d'équipe

**E1.** Décrivez le rolling update de l'API (version affichée par `/healthz` avant/après) et le rollback sur l'image cassée : commandes, durée, y a-t-il eu une coupure ?

> **Rolling update** (21:50:10 → 21:51:19 UTC, build + push compris) :
> `docker service update --image localhost:5000/pipeline-api:1.1.0 pipeline_api` → « 2 out of 2 tasks, converged ».
> `/healthz` est passé de `"version":"1.0.0"` à `"version":"1.1.0"`, replicas remplacés un par un
> (`parallelism: 1`, `order: start-first`). Aucune erreur dans la boucle `curl` (toutes les 0,5 s) : pas de coupure.
> **Rollback** : image `pipeline-api:broken` (`CMD ["false"]`) → les nouvelles tâches échouent → `failure_action: rollback`.
> `docker service inspect pipeline_api` : `rollback_completed localhost:5000/pipeline-api:1.1.0`,
> retour automatique à 1.1.0 sans erreur côté client.

**E2.** Quelle modification du contrat (`docs/CONTRAT.md`) avez-vous dû négocier entre rôles ? Lien vers l'issue ou la PR.

> Le contrat v1 (`docs/CONTRAT.md`) devait être validé par les 4 rôles avant le merge : chacun cochait sa case
> dans la ligne « Validé par ». Pendant la PR, un force-push a écrasé la coche Worker déjà posée, et le check
> `hygiene` a bloqué le merge. Muadh (Worker) a rétabli la ligne complète, puis chaque rôle a re-validé.
> Leçon : ne pas faire de force-push sur une branche partagée. PR : https://github.com/mohadiaaa/PROJET-DOCKER/pull/7 (issue #6).

**E3.** Quelle review vous a fait trouver un vrai problème ? Lien vers le commentaire.

> Séquence 0 : la PR de Muadh l'ajoutait avec le rôle Plateforme, déjà attribué à Electra dans sa propre PR.
> La relecture a repéré le conflit (deux membres sur le même rôle, et donc aucun sur Worker) : Muadh a refait
> sa PR à partir de `main` à jour, avec le rôle Worker, puis elle a été approuvée et mergée.
> PR : https://github.com/mohadiaaa/PROJET-DOCKER/pull/4

**E4.** Si vous deviez passer de 1 à 3 nœuds Swarm, que faudrait-il changer (registry, volumes, Floci…) ?

> Registry : `localhost:5000` n'est joignable que depuis le manager ; il faut une registry accessible par
> tous les nœuds (GHCR, ou registry avec TLS). Volumes : les named volumes sont locaux à un nœud ; il faut
> épingler Floci, Prometheus et Grafana sur un nœud (`placement.constraints`) ou utiliser un stockage partagé (NFS).
> Floci reste à 1 replica (avec état). Il faut 3 managers pour garder le quorum Raft si un nœud tombe ;
> secrets, configs et réseaux overlay fonctionnent déjà sur plusieurs nœuds.

## 6. Post-mortem d'incident (séquence 4)

| | |
|---|---|
| Issue | #… |
| PR de correction | #… |
| Détecté à / résolu à | … / … |

**Résumé** (2 lignes, compréhensible par un non-technicien) :

> …

**Chronologie** :

| Heure | Événement |
|---|---|
| | |

**Cause racine** (les « 5 pourquoi ») :

> …

**Ce qui a bien marché / ce qui a mal marché** :

> …

**Actions pour que ça ne se reproduise pas** (avec un responsable chacune) :

- [ ] …
