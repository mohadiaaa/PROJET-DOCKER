[1mdiff --git a/.github/CODEOWNERS b/.github/CODEOWNERS[m
[1mindex ceeca34..98cd4e4 100644[m
[1m--- a/.github/CODEOWNERS[m
[1m+++ b/.github/CODEOWNERS[m
[36m@@ -5,7 +5,7 @@[m
 # Équipe de 3 : la même personne remplace les placeholders LOGIN_INFRA et LOGIN_OPS.[m
 [m
 # Rôle 1 — API[m
[31m-/api/                    @LOGIN_API[m
[32m+[m[32m/api/                    @yodacly[m
 [m
 # Rôle 2 — Worker[m
 /worker/                 @LOGIN_WORKER[m
[36m@@ -20,6 +20,6 @@[m
 /observability/          @LOGIN_OPS[m
 [m
 # Fichiers communs : toute l'équipe[m
[31m-/docs/                   @LOGIN_API @LOGIN_WORKER @LOGIN_INFRA @LOGIN_OPS[m
[31m-/tests/                  @LOGIN_API @LOGIN_WORKER @LOGIN_INFRA @LOGIN_OPS[m
[31m-/RENDU.md                @LOGIN_API @LOGIN_WORKER @LOGIN_INFRA @LOGIN_OPS[m
[32m+[m[32m/docs/                   @yodacly @LOGIN_WORKER @LOGIN_INFRA @LOGIN_OPS[m
[32m+[m[32m/tests/                  @yodacly @LOGIN_WORKER @LOGIN_INFRA @LOGIN_OPS[m
[32m+[m[32m/RENDU.md                @yodacly @LOGIN_WORKER @LOGIN_INFRA @LOGIN_OPS[m
