# Pendiente (rama `fix/install-and-text-input`)

Estado a 2026-12-02. Nota de trabajo nuestra: quitarla antes de abrir un PR a `mxhm11cr/WSM`.

## Qué hay en la rama

Base: `main` con el PR #5. El PR #12 (ElectroUndead, cerrado) **no** está aquí.

| Commit | Estado |
|---|---|
| Actividad real del disco en `step_wait_first_boot` | Compila y pasa su test. Sin probar en una instalación completa |
| Texto Unicode (`VK_PACKET`) en las apps de Mac | Pasa su test y en Safari escribía. Supone el teclado U.S. en macOS; sin emojis |
| Teclas de signo por posición (WIP) | Pasa su test, pero **la ñ sigue saliendo mal en Safari** |

Los tests usan rutas `F:\WSM`: se pasaron en una copia con esas rutas cambiadas.
`WsmManager` no compila fuera del PC del autor (WebView2 en `F:/WSM/third_party`).

## Fallos encontrados

1. **Fin de instalación en falso.** WSM mira el tamaño de `disk.qcow2`. Con macOS en
   "Preparing: 51.5%" llevaba casi 5 minutos sin crecer mientras la VM escribía 700 MB cada 30 s.
   Según el código, a los 4 minutos habría seguido y apagado la VM. El 92 % es solo el tope de esa
   estimación. En reposo se midió menos de 0,1 MB cada 20 s (el umbral es 2 MB/s).
   Ni `main` ni el PR #12 lo arreglan.
2. **El PR #12 cierra la sesión.** Su vigilante (`wsm-offline-setup.sh`) mata Setup Assistant
   mientras es el "minibuddy"; loginwindow cierra entonces la sesión y macOS queda en el login.
   WSM dice "ready" y se queda en "Waking up…". Arreglado a mano en la VM quitando ese bloque; con
   el bloque quitado hay que pasar la bienvenida a mano.
3. **Biblioteca vacía.** Safari y App Store no se ofrecen: `renderApps` oculta `shelf` cuando no hay
   apps (`src/wsm-manager/app.js`). Arreglo de un par de líneas, buen PR. Para salir del paso:
   `POST /api/apps/add-builtin` con `/Applications/Safari.app`.
4. **Lista de Safari como otra ventana.** Las sugerencias llegan con capa 0 y WSM les da ventana
   propia en la barra de tareas. Falta saber en macOS qué ventana es hija de cuál.
5. **Rueda** demasiado rápida en Safari. El PR #19 toca esto; choca con la rama en
   `window_streamer.cpp` y los tests. En macOS se puso `com.apple.scrollwheel.scaling` a 5, que puede
   influir.
6. **`wsmd` pide arrancar con Windows** y enciende macOS escondido. Desactivado en el PC.

## Por dónde seguir con la ñ

- Los dos teclados (Windows y KeyPlus) mandan lo mismo: `vk=C0 scan=27` con la ventana en español.
- macOS tiene solo Spanish - ISO. En el escritorio la ñ sale bien; en las ventanas de WSM, no.
- Siguiente paso: mandar `semicolon` a macOS directamente (`POST /api/stream/key`) y ver qué letra
  sale. Así se sabe si el fallo está en WSM o en macOS.
- macOS tiene este teclado marcado como ANSI (`keyboardtype` 40): `<` y `º` pueden salir cambiadas.

## Escritorio

- Funciona: acceso directo "macOS", con su script en `C:\wsm\macos-escritorio\macOS.ps1`
  (8 núcleos, 16 GB, ventana propia, sin captura). Cierra `wsmd`, que esconde la ventana.
- Para soltar el teclado si se captura: Ctrl+Alt+Win.
- **Red:** ahora es el NAT de QEMU. Este QEMU admite `tap`, así que se puede poner en puente: hace
  falta un driver TAP, permisos de administrador y unirlo a la tarjeta de red. **Hacerlo delante del
  PC, no por escritorio remoto:** crear el puente corta la red un momento.
- Sin probar: Xcode y simulador. El iPhone por USB no se puede con `reims-ctl` en Windows.

## Instalación del PC

- `wsmd.exe` instalado: PR #5 + PR #12 + disco + teclas por posición, sin el arreglo de texto
  Unicode. El que lo lleva, sin las teclas por posición: `wsmd.exe.text-fix.bak`. El original:
  `wsmd.exe.0.2.1.bak`.
- Copia de macOS recién instalado: `C:\wsm\backup-macos-installed` (58 GB).
- `vm.toml` de WSM antes del modo escritorio: `vm.toml.wsm.bak`.

## KeyPlus (otro repo, sin commit)

- `windows/KeySender.cs`: manda teclas reales si la distribución de la ventana activa escribe el
  carácter; si no, Unicode. Probado en una ventana propia: 34 de 38 como teclas, texto idéntico.
- Falta probar con Bloq Mayús físico: el estado se lee con `GetKeyState` desde un hilo sin foco.
- Con Alt Gr (`@ # [ ] { }` en español) y las tildes sigue yendo como Unicode.
- No usar `ImmIsIME`: devuelve verdadero con todas las distribuciones.

## Antes de contribuir

- El autor dice que su próxima versión arregla la instalación: comprobar qué trae antes de abrir PR.
- Cada commit va a su propio PR. El WIP de la ñ no se publica hasta que funcione.
