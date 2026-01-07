Taller - proyecto minimal

Este repositorio contiene una versión minimal en un solo archivo `main.c`.
- Compilar: `make`
- Ejecutar: `./taller.exe` (Windows) o `./taller` (Unix)

El workspace fue restaurado a un único archivo según la petición del usuario.

---

## Distribución y Releases ✅

- He generado un ZIP de release en `release/taller-windows-x86_64.zip` que contiene el ejecutable `taller.exe` y este `README.md`.
- He añadido un workflow de GitHub Actions en `.github/workflows/windows-build.yml` que compila el proyecto en `windows-latest` y sube el ejecutable como artefacto; además crea una Release cuando empujas un tag `v*`.

Cómo crear una release desde tu máquina:

1. (Opcional) Crear un tag de versión: `git tag v1.0.0`
2. Empujar el tag: `git push origin v1.0.0`

Al empujar un tag `v*`, el workflow construirá y publicará el ejecutable en los artifacts y creará la Release con el binario.

Alternativa: crear la release manualmente con la herramienta `gh`:

- `gh release create v1.0.0 release/taller-windows-x86_64.zip -t "v1.0.0" -n "Release con ejecutable Windows"`

Notas:
- Por buenas prácticas, el repo ignora binarios (archivo `.gitignore` ya incluye `*.exe`), el ejecutable será distribuido como Release/artifact en vez de estar versionado en el árbol del repo.

