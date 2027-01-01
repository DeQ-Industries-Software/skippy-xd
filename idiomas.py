import os
locale = next((os.environ[k] for k in ('LANGUAGE','LC_ALL','LC_MESSAGES','LANG') if os.getenv(k)), 'en')
spanish = locale.split(':')[0].lower().split('_')[0].split('.')[0].split('-')[0] == 'es'
EN = dict(line.split('|',1) for line in """Detectar Hz…|Detect Hz…
Detectar frecuencia|Detect refresh rate
Usar frecuencia|Use refresh rate
Usar pantalla|Use display
Solo se copiarán los Hz. La pantalla del mosaico se elige en la pestaña Mosaico.|Only the refresh rate will be copied. Choose the overview display in the Layout tab.
Elige dónde abrir el mosaico. La frecuencia de la animación no cambiará.|Choose where to open the overview. The animation refresh rate will stay the same.
Pantalla|Display
Seguir al puntero|Follow pointer
Pantalla del mosaico|Overview display
Principal|Primary
Aplicar selección|Apply selection
Se aplicará una frecuencia de referencia de {} Hz.|The reference refresh rate will be set to {} Hz.
El máximo de Skippy-XD es de {} Hz.|Skippy-XD supports up to {} Hz.
Elige dónde abrir el mosaico. Seguir al puntero conserva la frecuencia actual. Pulsa Probar antes de guardar si quieres comprobarlo.|Choose where to open the overview. Follow pointer keeps the current refresh rate. Use Preview to test before saving.
No se encontró xrandr. Instala x11-xserver-utils en Ubuntu o xorg-xrandr en CachyOS.|Could not find xrandr. Install x11-xserver-utils on Ubuntu or xorg-xrandr on CachyOS.
No se pudo leer la frecuencia activa de las pantallas con xrandr.|Could not read the active display refresh rate with xrandr.
Movimiento|Motion
Entrada (ms)|Opening (ms)
Animar la vuelta|Animate return
Vuelta (ms)|Return (ms)
Fundido al volver|Fade on return
Frecuencia de referencia (Hz)|Reference refresh rate (Hz)
Con la vuelta en 0, su duración se calcula a partir de la entrada. Una entrada de 0 desactiva ambas animaciones.|Set return to 0 to calculate it from the opening duration. Set opening to 0 to disable both animations.
Mosaico|Layout
Distribución|Arrangement
Según la posición|By position
En filas|Rows
Filas compactas|Compact rows
Separación (px)|Spacing (px)
Ampliar ventanas pequeñas|Enlarge small windows
Conservar los marcos de XFCE|Keep XFCE window frames
Solo el monitor actual|Current monitor only
Reservar espacio para el panel|Reserve space for the panel
Selección|Selection
Mostrar el borde|Show border
Color del borde|Border color
Grosor (px)|Thickness (px)
Distancia a la ventana (px)|Gap (px)
Radio de las esquinas (px)|Corner radius (px)
Usa las flechas en el mosaico para comprobar el borde sobre distintas ventanas.|Use the arrow keys in the overview to see the border on different windows.
Iconos y etiquetas|Icons and labels
Mostrar iconos|Show icons
Tamaño del icono (px)|Icon size (px)
Mostrar etiquetas|Show labels
Contenido|Content
Aplicación|Application
Título de ventana|Window title
Desplazamiento vertical (px)|Vertical offset (px)
Opacidad de etiqueta (0–255)|Label opacity (0–255)
Ajustes de Skippy-XD|Skippy-XD Settings
Atajos|Shortcuts
Restaurar valores originales|Restore defaults
Probar|Preview
Abrir el mosaico sin guardar. Esc para salir.|Open the overview without saving. Press Esc to exit.
Guardar|Save
Perfil original restaurado en|Default profile restored in
Perfil ilegible|Unreadable profile
Se muestra el perfil original. El perfil personal no se ha modificado.|Showing the default profile. Your personal profile is unchanged.
Sin guardar|Unsaved
Perfil original|Default profile
Guardado|Saved
Cancelar|Cancel
Cerrar|Close
¿Descartar los cambios sin guardar?|Discard unsaved changes?
Descartar|Discard
¿Restaurar el perfil original? Los atajos se conservarán sin cambios.|Restore the default profile? Shortcuts will stay unchanged.
No se pudo completar la prueba. Comprueba la instalación de Skippy-XD.|Preview failed. Check your Skippy-XD installation.
No se pudo consultar o modificar el atajo de XFCE.|Could not read or change the XFCE shortcut.
Capturar atajo|Capture shortcut
Pulsa un botón lateral o central del ratón.|Press a side or middle mouse button.
Pulsa una combinación de teclas.|Press a key combination.
Esc para cancelar.|Press Esc to cancel.
Usa un botón lateral o central. Esc para cancelar.|Use a side or middle button. Press Esc to cancel.
Usa Ctrl, Alt, Super o una tecla de función. Esc para cancelar.|Use Ctrl, Alt, Super or a function key. Press Esc to cancel.
No se pudo iniciar la captura. Cierra otros menús e inténtalo de nuevo.|Could not start capture. Close other menus and try again.
Inicio|Startup
Iniciar Skippy-XD al iniciar sesión|Start Skippy-XD at login
Skippy-XD se ejecutará en segundo plano sin abrir el mosaico. Esta opción es independiente de los atajos y se aplicará al iniciar la próxima sesión.|Skippy-XD will run in the background without opening the overview. This setting is independent of your shortcuts and takes effect at your next login.
Teclado|Keyboard
Ratón|Mouse
Capturar…|Capture…
Quitar|Remove
Pulsa Guardar para aplicar los atajos. Puedes combinar un botón lateral o central con Ctrl, Alt, Mayús o Super. El botón elegido deja de realizar su acción habitual.|Click Save to apply shortcuts. You can combine a side or middle button with Ctrl, Alt, Shift or Super. The chosen shortcut replaces its usual action.
Sin asignar|Unassigned
XFCE no disponible|XFCE unavailable
Mayús|Shift
Botón|Button
¿Asignar a Skippy-XD?|Assign to Skippy-XD?
¿Quitar este atajo de Skippy-XD?|Remove this Skippy-XD shortcut?
Asignar|Assign
XFCE ya tiene asignado ese atajo. Elige otro.|XFCE already uses that shortcut. Choose another.
El atajo ha cambiado. Vuelve a intentarlo.|The shortcut has changed. Try again.
Ya existe una entrada de inicio diferente.|A different startup entry already exists.
No se pudo reservar el botón. Pausa el otro programa del ratón o elige otro botón.|Could not reserve the button. Pause your other mouse utility or choose another button.
Escritorios|Workspaces
Cambiar de escritorio con el ratón|Switch workspaces with the mouse
Velocidad de la animación (%)|Animation speed (%)
Orientación|Orientation
Automática|Automatic
Horizontal|Horizontal
Vertical|Vertical
Triple búfer para el cubo|Triple buffering for the cube
Animación|Animation
Deslizamiento|Slide
Cortinilla|Cover
Cubo|Cube
Cubo ligero|Lightweight cube
Doble rebote al llegar al borde|Bounce twice at the edge
Indicador|Indicator
Centro de la pantalla|Center of screen
Puntero del ratón|Mouse pointer
Oculto|Hidden
Tamaño del indicador (%)|Indicator size (%)
Mantén pulsado el botón que elegiste en Atajos y mueve el ratón en la dirección de los escritorios. Un clic breve abre la vista de ventanas.|Hold the button you chose in Shortcuts and move the mouse along the workspace axis. A short click opens the window overview.
Los cambios se aplican al guardar. Al 100 %, la animación dura 555 ms.|Changes take effect when saved. At 100%, the animation lasts 555 ms.""".splitlines())

def tr(s):
    return s if spanish else EN.get(s,s)
