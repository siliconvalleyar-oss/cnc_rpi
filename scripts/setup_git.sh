#!/bin/bash
# =============================================================================
# setup_git.sh - Script interactivo para configurar el repositorio Git
# -----------------------------------------------------------------------------
# Pregunta al usuario los datos necesarios y configura el repositorio Git,
# incluyendo la creación remota y el push inicial.
# -----------------------------------------------------------------------------

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PROJECT_NAME="$(basename "$PROJECT_ROOT")"

echo "========================================="
echo "  Setup Git Repository for BASIC Project"
echo "========================================="
echo ""

# 1. Preguntar nombre de usuario
echo "--- Configuración de Usuario Git ---"
read -p "Nombre de usuario en GitHub/GitLab: " GIT_USER

# 2. Verificar/pedir credenciales
echo ""
echo "--- Credenciales de Git ---"
echo "Se verificará la configuración global de git."
echo ""

# Verificar si ya tiene configurado user.name y user.email
EXISTING_NAME=$(git config user.name 2>/dev/null || echo "")
EXISTING_EMAIL=$(git config user.email 2>/dev/null || echo "")

if [[ -n "$EXISTING_NAME" && -n "$EXISTING_EMAIL" ]]; then
    echo "Configuración actual de git encontrada:"
    echo "  user.name: $EXISTING_NAME"
    echo "  user.email: $EXISTING_EMAIL"
    read -p "¿Desea usar estos datos? (y/n): " USE_EXISTING
    if [[ "$USE_EXISTING" =~ ^[SsYy]$ ]]; then
        GIT_NAME="$EXISTING_NAME"
        GIT_EMAIL="$EXISTING_EMAIL"
    else
        read -p "Nombre para git config: " GIT_NAME
        read -p "Email para git config: " GIT_EMAIL
        git config --global user.name "$GIT_NAME"
        git config --global user.email "$GIT_EMAIL"
    fi
else
    read -p "Nombre para git config: " GIT_NAME
    read -p "Email para git config: " GIT_EMAIL
    git config --global user.name "$GIT_NAME"
    git config --global user.email "$GIT_EMAIL"
fi

# 3. Preguntar nombre del repositorio
echo ""
echo "--- Nombre del Repositorio ---"
read -p "Nombre del repositorio (por defecto: $PROJECT_NAME): " REPO_NAME
if [[ -z "$REPO_NAME" ]]; then
    REPO_NAME="$PROJECT_NAME"
fi

# 4. Preguntar visibilidad
echo ""
echo "--- Visibilidad del Repositorio ---"
PS3="Elija el tipo de repositorio: "
options=("Público" "Privado" "Cancelar")
select VISIBILITY in "${options[@]}"; do
    case "$VISIBILITY" in
        Público)
            VISIBILITY_FLAG="--public"
            break
            ;;
        Privado)
            VISIBILITY_FLAG="--private"
            break
            ;;
        Cancelar)
            echo "Configuración cancelada."
            exit 1
            ;;
        *) echo "Opción inválida, intente de nuevo." ;;
    esac
done

# 5. Intentar crear repositorio con GitHub CLI
echo ""
echo "--- Creando repositorio remoto ---"
if command -v gh >/dev/null 2>&1; then
    echo "Usando GitHub CLI (gh)..."
    # Intentar crear el repositorio
    if gh repo create "$REPO_NAME" $VISIBILITY_FLAG --source=. --remote=origin --push 2>&1; then
        echo "✅ Repositorio creado y push exitoso con gh CLI"
        exit 0
    else
        echo "⚠️  Error al usar gh CLI, intentando método manual..."
    fi
else
    echo "GitHub CLI no encontrado, usando método manual..."
fi

# 6. Método manual: crear remote y push
echo ""
echo "Configurando remote manualmente..."

# Preguntar si ya tiene un repositorio creado
read -p "¿Ya creó el repositorio en GitHub/GitLab manualmente? (y/n): " MANUAL_REPO

if [[ "$MANUAL_REPO" =~ ^[SsYy]$ ]]; then
    read -p "URL del repositorio (https://github.com/USUARIO/REPO.git): " REPO_URL
    if [[ -z "$REPO_URL" ]]; then
        echo "ERROR: Debe proporcionar la URL del repositorio."
        exit 1
    fi
    
    # Configurar remote y push
    git remote add origin "$REPO_URL"
    git branch -M main
    git push -u origin main
    
    # Preguntar si hacer push de tags
    read -p "¿Desea hacer push de los tags? (y/n): " PUSH_TAGS
    if [[ "$PUSH_TAGS" =~ ^[SsYy]$ ]]; then
        git push origin --all
        git push origin --tags
    fi
    
    echo "✅ Repositorio configurado y push completado"
else
    # Intentar crear repositorio vía API curl (ejemplo básico)
    echo "Intento de creación vía API..."
    echo "Para crear el repositorio debe visitar:"
    echo "  https://github.com/new o usar la API de GitHub"
    echo ""
    read -p "Presione Enter después de crear el repositorio manualmente, o 'q' para salir: " INPUT
    
    if [[ "$INPUT" != "q" && "$INPUT" != "Q" ]]; then
        git remote add origin "$REPO_URL"
        git branch -M main
        git push -u origin main
        echo "✅ Remote configurado y push completado"
    fi
fi

# 7. Resumen final
echo ""
echo "========================================="
echo "  Configuración Git completada"
echo "========================================="
echo ""
echo "Usuario: $GIT_NAME"
echo "Email: $GIT_EMAIL"
echo "Repositorio: $REPO_NAME"
echo "Remote: origin"
echo "Rama: main"
echo ""
echo "Próximos pasos:"
echo "  git status          # Ver estado"
echo "  git log --oneline   # Ver historial"
echo "  git tag             # Ver tags"
