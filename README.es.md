# Skippy-XD · DeQ Industries · v1.1.6

[English](README.md) · [Descargas](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6) · [Cambios](CHANGELOG.md) · [Licencia](COPYING)

Abre un mosaico de ventanas con el atajo de teclado o el botón del ratón que elijas. Selecciona una ventana o vuelve a la anterior con **Esc**, un clic en el fondo o el mismo atajo. Mantén pulsado el botón y mueve el ratón para cambiar de escritorio con una animación.

**Plank es compatible de serie.** Déjalo como está. El lanzador excluye el dock del mosaico para evitar la barra negra.

Para equipos antiguos, prueba **Escritorios → Cubo ligero**. Mantiene el giro y simplifica la perspectiva. Si todavía hay tirones, prueba **Deslizamiento**. El triple búfer usa la opción que antes se llamaba doble búfer y conserva tu elección.

**Novedades de la 1.1.6.** El proceso del ratón prepara X11 y las fuentes con antelación. Cosmos reutiliza las posiciones cuando la distribución sigue igual. Skippy prepara los iconos y títulos redondeados entre refrescos. [Lista de cambios](CHANGELOG.md).

**Para ver las capturas con teclado**, abre el mosaico con `skippy-xd-deq` o `./iniciar`. El lanzador inicia la caché aunque no hayas asignado un botón. Con el compositor activo, abre una ventana, minimízala y vuelve a abrir el mosaico. Si ya estaba minimizada al iniciar la caché, restáurala y minimízala una vez. Para capturar desde el inicio de sesión activa **Inicio**. Las imágenes permanecen en memoria hasta que se descartan o cierras sesión.

## Antes de empezar

Necesitas una sesión **X11**. Abre Terminal y ejecuta `echo "$XDG_SESSION_TYPE"`. Si devuelve `wayland`, cierra la sesión y elige una sesión X11, por ejemplo XFCE, al entrar. En XFCE activa la composición en **Ajustes → Ajustes del gestor de ventanas → Compositor**. Para cambiar de escritorio crea al menos dos en **Ajustes → Áreas de trabajo**.

Elige una sola vía de instalación. Si prefieres compilar desde GitHub, pasa directamente al paso 1.

## CachyOS · x86_64

Descarga `skippy-xd-deq-1.1.6-1-x86_64.pkg.tar.zst` y `SHA256SUMS.release` de [la versión 1.1.6](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6). Abre una terminal en esa carpeta. Ejecuta cada línea por separado y detente si falla la comprobación.

```bash
grep '  skippy-xd-deq-1.1.6-1-x86_64.pkg.tar.zst$' SHA256SUMS.release | sha256sum -c -
sudo pacman -U ./skippy-xd-deq-1.1.6-1-x86_64.pkg.tar.zst
skippy-xd-deq-settings
```

Si ya usabas Skippy, cierra sesión y vuelve a entrar. Para **compilar un paquete local** descarga el `PKGBUILD` y `SHA256SUMS.release` en una carpeta vacía. Revisa el archivo y ejecuta estos comandos. Solo el primero lleva sudo.

```bash
sudo pacman -S --needed base-devel
grep '  PKGBUILD$' SHA256SUMS.release | sha256sum -c - && makepkg -si
```

## Ubuntu o Xubuntu 24.04 de 64 bits · Instalación sin compilar

Ejecuta `dpkg --print-architecture`. Si devuelve `amd64`, descarga `skippy-xd-deq_1.1.6_amd64.deb` y `SHA256SUMS.release` desde [la versión 1.1.6](https://github.com/DeQ-Industries-Software/skippy-xd/releases/tag/v1.1.6). Abre la carpeta donde están los dos archivos, pulsa el botón derecho y elige **Abrir en una terminal**.

Ejecuta estas líneas de una en una. Si falla la comprobación, detente y vuelve a descargar los archivos.

```bash
grep '  skippy-xd-deq_1.1.6_amd64.deb$' SHA256SUMS.release | sha256sum -c -
sudo apt install ./skippy-xd-deq_1.1.6_amd64.deb
skippy-xd-deq-settings
```

El lanzador se llama `skippy-xd-deq`. Continúa en el paso 3. Si has actualizado el paquete, cierra la sesión y vuelve a entrar para cargar la nueva versión.

## 1. Compilar desde GitHub · Instalar las herramientas

Abre Terminal. Copia únicamente el bloque de tu distribución. Cuando se pida tu contraseña, escríbela aunque no aparezcan caracteres y pulsa Intro. Si un comando termina con error, corrígelo antes de continuar.

### Ubuntu 24.04 o Xubuntu 24.04

```bash
sudo apt-get update
sudo apt-get install -y git build-essential meson ninja-build pkg-config util-linux libx11-dev libx11-xcb-dev libxcb1-dev libxcursor-dev libxcomposite-dev libxdamage-dev libxext-dev libxfixes-dev libxft-dev libxinerama-dev libxrender-dev libxpresent-dev libxrandr-dev x11-xserver-utils libjpeg-dev libpng-dev libgif-dev zlib1g-dev python3-gi gir1.2-gtk-3.0 xfconf
```

### CachyOS o Arch Linux

```bash
sudo pacman -S --needed git base-devel meson ninja pkgconf util-linux libx11 libxcb libxcursor libxcomposite libxdamage libxext libxfixes libxft libxinerama libxrender libxpresent libxrandr xorg-xrandr libjpeg-turbo libpng giflib zlib python-gobject gtk3 xfconf
```

## 2. Descargar, verificar y compilar

Abre un par de ventanas para probar el mosaico. En la misma terminal ejecuta las líneas de este bloque en orden, sin sudo. Si ya existe la carpeta de destino, usa otro nombre tanto al descargar como al entrar en ella.

Ejecuta cada línea por separado. Si falla alguna, detente. La verificación comprueba los archivos de esta versión antes de compilar. Para probar el mosaico sin añadir una entrada al menú, omite la línea `./instalar-menu`.

```bash
mkdir -p ~/.local/opt
git clone --branch v1.1.6 --depth 1 https://github.com/DeQ-Industries-Software/skippy-xd.git ~/.local/opt/skippy-v1.1.6
cd ~/.local/opt/skippy-v1.1.6
sha256sum --quiet -c SHA256SUMS
./compilar
test -x build/skippy-xd && python3 tests/translations.py
./instalar-menu
./iniciar
```

Si `sha256sum` no muestra nada, la comprobación ha ido bien. Espera al mensaje de compilación terminada. El último comando abre el mosaico. Pulsa **Esc** para volver al escritorio. Ejecuta `./ajustes` o busca **Ajustes de Skippy-XD** en el menú.

Conserva la carpeta de instalación. El menú y los atajos apuntan a ella. Para abrir el mosaico usa `./iniciar`, que carga tu perfil y permite cerrar el mosaico con el mismo atajo.

### Recompilar sin GitHub

Guarda el archivo de fuentes y su fichero `.sha256` de la misma versión. Una vez instaladas las herramientas del paso 1 puedes compilar sin conexión. Abre una terminal en la carpeta de las descargas y ejecuta estas líneas. Continúa solo si la primera comprobación es correcta.

```bash
sha256sum -c skippy-deq-v1.1.6.tar.gz.sha256
mkdir -p ~/.local/opt
tar -xzf skippy-deq-v1.1.6.tar.gz -C ~/.local/opt
cd ~/.local/opt/skippy-deq-v1.1.6
./compilar
test -x build/skippy-xd && python3 tests/translations.py
./instalar-menu
./iniciar
```

### Compilar para un procesador antiguo

Para el uso local, compila en el equipo de destino con los pasos 1 y 2. Para distribuir un paquete genérico, usa un entorno de compilación de Arch x86-64 básico con los objetos de inicio de glibc genéricos. En CachyOS, cambiar solo `-march` puede dejar requisitos v3 en el ejecutable. Tras compilar, revisa el resultado con el comando siguiente. Si la línea de requisitos indica v2, v3 o v4, ese binario no sirve para un Core 2 Duo. Comprueba también las bibliotecas y prueba el paquete en el equipo de destino.

```bash
LC_ALL=C readelf -n build/skippy-xd | grep "ISA needed"
```

## 3. Elegir los atajos y el inicio automático

1. En **Atajos**, pulsa **Capturar…** junto a **Ratón**. Pulsa el botón central o uno lateral. Puedes combinarlo con Ctrl, Alt, Mayús o Super. El botón pierde su acción habitual. Desactiva cualquier otra aplicación que lo intercepte.
2. Si quieres usar el teclado, pulsa **Capturar…** junto a **Teclado** y usa una tecla de función libre o una combinación con Ctrl, Alt o Super. Esta opción usa XFCE. Esc cancela la captura.
3. En **Inicio**, marca **Iniciar Skippy-XD al iniciar sesión**. Pulsa **Guardar**. Para borrar un atajo usa **Quitar** y **Guardar**.
4. Un clic breve abre el mosaico. Pulsa una miniatura para activarla. Con el teclado puedes usar Intro o Espacio. El atajo de teclado abre el mosaico y el gesto de cambio de escritorio se hace con el ratón.

## 4. Configurar el cambio de escritorio

En **Escritorios** activa el gesto y elige **Cubo**, **Cubo ligero**, **Deslizamiento** o **Cortinilla**. El **doble rebote** se puede activar en cualquier animación. El **triple búfer** permite preparar hasta dos fotogramas por adelantado con X11 Present en ambos modos de cubo. La superficie adicional ocupa unos 8 MiB a 1080p durante el gesto. El deslizador de velocidad va del 50 al 120 %. Los valores anteriores más altos se limitan al 120 %. Pulsa **Guardar** y prueba el siguiente gesto. Al 100 %, el recorrido principal dura 555 ms, más la preparación y el rebote opcional.

- **Orientación**. Automática detecta una fila o una columna. También puedes forzar Horizontal o Vertical. Mantén pulsado el botón y mueve el ratón a un lado o arriba y abajo. Invierte la dirección sin soltar para volver. Con dos escritorios, ambos sentidos llevan al otro.
- **Indicador**. Elige el centro de la pantalla, el puntero o la opción de ocultarlo. El tamaño va del 75 al 200 %. Los puntos y las flechas se orientan con el gesto.
- **Guardar** aplica los cambios al siguiente gesto. **Probar** abre únicamente el mosaico de ventanas.

## 5. Pantallas, ventanas minimizadas y copias de seguridad

En **Movimiento → Detectar Hz…** selecciona el monitor y pulsa **Usar frecuencia**. En **Mosaico → Pantalla del mosaico** decide dónde se abre la vista o elige **Seguir al puntero**. Son opciones independientes. La detección no cambia la resolución ni la frecuencia del sistema.

Las ventanas minimizadas se ven oscurecidas con un indicador azul. La caché guarda la última imagen visible en memoria durante la sesión X11 y sobrevive al reinicio del proceso del ratón. Se vacía al cerrar la sesión. Si una ventana ya estaba minimizada antes de arrancar la caché, restáurala y minimízala una vez. Mientras no haya imagen se verá el icono o el símbolo de ventana.

Guarda una copia de `~/.config/skippy-deq/skippy-xd/skippy-xd.rc`. El perfil anterior queda en `skippy-xd.rc.bak`. **Restaurar valores originales** conserva los atajos y el inicio automático. Desde la carpeta de fuentes puedes ejecutar `./ajustes --restaurar`.

El botón y el inicio se guardan en `~/.config/autostart/skippy-deq.desktop`. Si usas `XDG_CONFIG_HOME`, sustituye a `~/.config`. Al cambiar de carpeta, anota y quita los atajos y desactiva el inicio desde la versión anterior. Guarda, cierra la sesión y vuelve a entrar. Compila en la nueva carpeta y vuelve a asignarlos allí. Conserva el perfil personal. Si cambias de ordenador, compila de nuevo en lugar de copiar la carpeta `build`.

## Si algo falla

- Si falta una biblioteca, repite el paso 1 y ejecuta `./compilar`.
- Si no aparece el mosaico, comprueba que la sesión es X11 y ejecuta `./iniciar` en Terminal para leer el error.
- Si no cambia el escritorio, comprueba el compositor, el número de escritorios, la asignación del ratón y el interruptor de **Escritorios**.
- Si ves las preferencias antiguas, abre `./ajustes` en la nueva carpeta o `skippy-xd-deq-settings` si usas el paquete. Comprueba que el título indica v1.1.6.

Basado en [skippy-xd de felixfung](https://github.com/felixfung/skippy-xd/commit/455b3ebcdfd67a2fa1d0315a68c547e3bfa3b2bd). Se conservan los avisos originales y la [licencia GPL](COPYING). El archivo `version.txt` identifica la versión original.
