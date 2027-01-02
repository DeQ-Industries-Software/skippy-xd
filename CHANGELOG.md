# Changelog

## 1.1.6 · Faster overview and rounded labels

- With a mouse shortcut enabled, Skippy opens the X11 connection and loads the label font before you press the button. It still checks the current windows when you press.
- Skippy groups X11 queries and reuses the Cosmos layout when the screen, spacing and ordered window rectangles match. This session cache holds coordinates and sizes only.
- During the opening animation, Skippy uses time between refreshes to prepare icons and labels. It adjusts the work to the time available before the next refresh.
- Window and application names now have rounded backgrounds and extra horizontal padding.
- In **Workspaces**, use the animation speed slider from 50% to 120% in one-point steps. The default is 100%. Older settings above 120% run at 120%. This control leaves the overview duration unchanged.

## 1.1.6 · Apertura más rápida y títulos redondeados

- Con un botón del ratón asignado, Skippy abre la conexión X11 y carga la fuente de los títulos antes de la pulsación. Al pulsar, comprueba qué ventanas hay en ese momento.
- Skippy agrupa las consultas a X11 y reutiliza la distribución Cosmos si coinciden la pantalla, la separación y la geometría de las ventanas en el mismo orden. Esta caché de sesión solo guarda posiciones y tamaños.
- Durante la apertura, Skippy prepara los iconos y títulos entre fotogramas según el tiempo disponible hasta el siguiente refresco.
- Los nombres de las ventanas y aplicaciones tienen un fondo con esquinas redondeadas y más margen lateral.
- En **Escritorios**, el deslizador permite ajustar la velocidad del cambio de escritorio del 50 al 120 % en pasos de un punto. El valor predeterminado es el 100 %. Los valores antiguos superiores al 120 % se limitan al 120 %. La duración del mosaico sigue siendo independiente.

## 1.1.5 · Minimized previews and older CPUs

- The launcher starts the in-memory X11 snapshot cache even without a mouse shortcut. The overview checks both the listener and the independent cache for the last visible image.
- Minimized windows fade into their final tiles without flashing at full size. The overview reserves space below each preview for its caption.
- The CachyOS package targets baseline x86-64, including the startup objects used at link time. This fixes the unintended x86-64-v3 requirement of the 1.1.4 binary.

## 1.1.5 · Miniaturas de ventanas minimizadas y procesadores antiguos

- El lanzador inicia la caché en memoria de X11 incluso sin atajo de ratón. El mosaico busca la última imagen visible tanto en el proceso del ratón como en la caché independiente.
- Las ventanas minimizadas aparecen con un fundido en su posición final sin mostrarse antes a tamaño completo. El mosaico reserva espacio bajo las miniaturas para los títulos.
- El paquete de CachyOS usa x86-64 básico también en los objetos de arranque del enlazador. Se corrige el requisito involuntario de x86-64-v3 del binario 1.1.4.

## 1.1.4 · Faster overview and lightweight cube

- Open the overview with fewer X11 requests and fewer full-size image copies. Window labels share a font.
- Start the return animation sooner after a selection or cancellation. The configured motion duration stays the same.
- Choose **Workspaces → Lightweight cube** to draw each face as a single rectangle. The original **Cube** keeps its perspective. Both support triple buffering with X11 Present.
- Keep the capture connection ready between gestures and reuse the repaint interval while preparing the next workspace.
- Older graphics hardware may still stutter. Try **Slide** if the lightweight cube is uneven.

## 1.1.4 · Mosaico más rápido y cubo ligero

- El mosaico hace menos consultas a X11 y evita copias de imágenes a tamaño completo. Los títulos comparten la fuente.
- La vuelta empieza antes al elegir una ventana o cancelar el mosaico. Se mantiene la duración configurada del movimiento.
- En **Escritorios → Cubo ligero**, cada cara se dibuja con un solo rectángulo. **Cubo** conserva la perspectiva original. Ambos admiten triple búfer con X11 Present.
- Skippy reutiliza la conexión de captura entre gestos y prepara el escritorio de destino mientras se redibujan las ventanas.
- En equipos antiguos aún puede haber tirones. Si el cubo ligero no va fluido, prueba **Deslizamiento**.

## 1.1.3 · Animated workspace switching

Hold the assigned mouse button and move to switch workspaces. Reverse direction without releasing to go back. A short click opens the overview.

- Choose Cube, Slide or Cover, with optional double bounce, speed control and double buffering for Cube.
- Follow a horizontal or vertical workspace layout automatically or choose the axis yourself. Show animated dots on screen, on the pointer or nowhere.
- Prepare the overview while the button is held. Keep minimized previews in memory across listener restarts within the same X11 session.
- Build from source on Ubuntu, Xubuntu, CachyOS or Arch. An amd64 package is available for Ubuntu 24.04. Use an X11 session with compositing enabled.

## 1.1.3 · Cambio de escritorio animado

Mantén pulsado el botón asignado y mueve el ratón para cambiar de escritorio. Invierte la dirección sin soltar para volver. Un clic breve abre el mosaico.

- Elige Cubo, Deslizamiento o Cortinilla. Ajusta la velocidad, el doble rebote y el doble búfer del cubo.
- Detecta una fila o columna de escritorios o elige la orientación manualmente. Muestra los puntos en pantalla, en el puntero u ocúltalos.
- El mosaico se prepara al pulsar el botón. Las miniaturas minimizadas se conservan en memoria al reiniciar el proceso del ratón dentro de la misma sesión X11.
- Compila desde las fuentes en Ubuntu, Xubuntu, CachyOS o Arch. Hay un paquete amd64 para Ubuntu 24.04. Usa X11 con el compositor activado.

## 1.1.2 · Minimized window previews and readable labels

- Show the last visible image of minimized windows when the background process is running and X11 compositing is available.
- Dim saved previews slightly and center a blue minimize symbol over the image. Add a matching “Minimized” or “Minimizado” caption where space allows.
- Use an opaque tile with the window title and an icon or window symbol when no saved image is available. This prevents blank previews and stray pixels.
- Restore keyboard focus to the original child window when returning to the same application, provided the child is still visible and belongs to that window.
- Keep labels above the thumbnails and move them inside their own preview when they would overlap a neighboring window.

## 1.1.1 · Animated return on cancel

- Press Esc or left-click an empty area of the overview to return to the window that was active when you opened Skippy-XD. Highlighting another thumbnail does not change the destination.
- Both actions now use the same return animation as pressing the shortcut again. They respect your existing animation settings.

## 1.1.0 · Display selection, refresh rates and shortcuts

- Choose a display for the overview or follow the pointer. If the chosen display is unavailable, the overview follows the pointer.
- Detect the active refresh rate of any connected display without changing where the overview opens or modifying the desktop display settings.
- Preserve two decimal places in the settings panel, saved profile and animation timing. Rates such as 59.82 Hz and 60.00 Hz now remain distinct.
- Add the RandR development library and `xrandr` utility to the Ubuntu and CachyOS installation instructions.

- Capture a keyboard shortcut in XFCE or assign a middle or side mouse button directly in Skippy-XD. Press the same shortcut again to return to the original window.
- Use the new Startup tab to run Skippy-XD in the background at login, independently of the mouse assignment.
- Save pending shortcut changes together with your preferences. Restoring the default visual profile preserves your shortcuts and startup choice.
- The settings panel and application menu now follow your session language, with English and Spanish available.
- The window manager draws the settings window’s title bar and controls. The title includes the public release number.

## 1.0.0 · First public release by DeQ Industries

- Choose from three window layouts with live previews, icons and labels on X11.
- Animate the transition into and out of the overview with XPresent when available. Press the shortcut again to return to the original window.
- Customize the selection border’s color, thickness, spacing and corner radius.
- Keep XFWM4 window frames visible and exclude Plank to prevent a black rectangle at the bottom of the screen.
- Preview changes in the GTK 3 settings panel, back up the previous profile automatically and restore the original settings.
- Build and install for a single user with scripts and instructions for Ubuntu and CachyOS.

This edition is based on Skippy-XD 0.10.7.1. See the [upstream changelog](CHANGELOG) for earlier releases.
