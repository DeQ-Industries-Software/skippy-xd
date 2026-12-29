# Skippy-XD · DeQ Industries · v1.0.0

Edición personal de DeQuevedo para Linux con X11. Incluye la vista de ventanas, animación de entrada y retorno, borde azul, marcos de XFWM4, etiquetas, exclusión de Plank y segunda pulsación para volver a la ventana original.

*DeQuevedo proudly presents yet another fine shitware release no one was waiting for!*

[Historial de cambios](CHANGELOG.md) · [Descargas](https://github.com/DeQ-Industries-Software/skippy-xd/releases) · [Licencia](COPYING)

## Antes de empezar

Esta edición requiere **X11**. Se ha probado en XFCE con XFWM4. Comprueba la sesión con `echo "$XDG_SESSION_TYPE"`. Si devuelve `wayland`, inicia una sesión X11 compatible, por ejemplo XFCE, antes de ejecutar Skippy.

## 1. Instalar dependencias

### Ubuntu 24.04 o Xubuntu 24.04

```bash
sudo apt-get update
sudo apt-get install -y git build-essential meson ninja-build pkg-config util-linux libx11-dev libxcomposite-dev libxdamage-dev libxext-dev libxfixes-dev libxft-dev libxinerama-dev libxrender-dev libxpresent-dev libjpeg-dev libpng-dev libgif-dev zlib1g-dev python3-gi gir1.2-gtk-3.0
```

### CachyOS o Arch Linux

```bash
sudo pacman -S --needed git base-devel meson ninja pkgconf util-linux libx11 libxcomposite libxdamage libxext libxfixes libxft libxinerama libxrender libxpresent libjpeg-turbo libpng giflib zlib python-gobject gtk3
```

## 2. Recuperar la v1.0.0 en un equipo nuevo

Usa una carpeta nueva. Ejecuta estos comandos como usuario normal desde una terminal de tu sesión gráfica.

```bash
mkdir -p ~/.local/opt
git clone --branch v1.0.0 --depth 1 https://github.com/DeQ-Industries-Software/skippy-xd.git ~/.local/opt/skippy-v1.0.0
cd ~/.local/opt/skippy-v1.0.0
sha256sum -c SHA256SUMS
./compilar
./instalar-menu
./iniciar
```

Pulsa Esc para cerrar el mosaico. Para abrir las preferencias, busca **Ajustes de Skippy-XD** en el menú o ejecuta `./ajustes`.

### Recuperación sin GitHub

Guarda el archivo de la publicación y su fichero de suma junto a tu copia personal de ajustes. Con las dependencias instaladas puedes recompilar sin conexión. Desde la carpeta donde guardaste los dos archivos, ejecuta lo siguiente en lugar de clonar el repositorio.

```bash
sha256sum -c skippy-deq-v1.0.0.tar.gz.sha256
mkdir -p ~/.local/opt
tar -xzf skippy-deq-v1.0.0.tar.gz -C ~/.local/opt
cd ~/.local/opt/skippy-deq-v1.0.0
./compilar
./instalar-menu
./iniciar
```

El ejecutable se genera en build/skippy-xd. Usa siempre iniciar para aplicar el perfil y habilitar la segunda pulsación. No hace falta instalar nada en /usr. Si cambias de CPU o de distribución, vuelve a extraer el archivo original y compila allí. Evita trasladar el directorio build de una máquina a otra.

## 3. Super+W en XFCE

En Configuración → Teclado → Atajos de aplicación, asigna Super+W a la ruta absoluta que devuelve este comando desde la carpeta del proyecto:

    realpath iniciar

También puedes consultar el atajo actual y cambiarlo desde una terminal de XFCE. Guarda el valor anterior si quieres poder restaurarlo.

    xfconf-query -c xfce4-keyboard-shortcuts -p '/commands/custom/<Super>w'
    xfconf-query -c xfce4-keyboard-shortcuts -p '/commands/custom/<Super>w' -n -t string -s "$(realpath iniciar)"

La primera pulsación abre el mosaico. Señala una miniatura distinta y vuelve a pulsar Super+W para comprobar que regresa a la ventana original. El clic izquierdo, Intro y Espacio eligen la ventana señalada. Escape cancela sin animación. El botón central solicita cerrar la ventana y el derecho la minimiza.

## 4. Ajustes y copias de seguridad

Abre Ajustes de Skippy-XD desde el menú de XFCE o ejecuta ./ajustes. Probar abre el mosaico con los cambios temporales. Pulsa Esc para cerrar la prueba. Guardar aplica el perfil a partir de la próxima apertura. Restaurar valores originales pide confirmación y recupera el archivo original completo, incluido cualquier ajuste que no figure en la interfaz.

El perfil personal se guarda en ~/.config/skippy-deq/skippy-xd/skippy-xd.rc (se respeta XDG_CONFIG_HOME). Al sobrescribirlo se conserva la versión anterior como skippy-xd.rc.bak. Para migrar tus ajustes, copia también el perfil personal. No edites la referencia de rapido-config. Puedes recuperar los valores originales sin abrir GTK con este comando desde la carpeta de instalación.

    ./ajustes --restaurar

El motor conserva los valores originales cuando falta la sección [deq]. returnMs = 0 calcula la duración de vuelta como 7/6 de la entrada, más el margen de sincronización. Los interruptores reverseEnabled, fadeEnabled y ringEnabled usan 1 o 0. ringWidth, ringGap y ringRadius se expresan en píxeles y ringColor en hexadecimal RGB.

 El perfil usa animationDuration = 286, animationRefresh = 60 e includeFrame = true. Si cambia el monitor, consulta el modo activo con xrandr --current y ajusta animationRefresh al entero más cercano a los Hz del monitor principal. El perfil está afinado para 60 Hz. La presentación utiliza XPresent si está disponible.

Para registrar tiempos de XPresent en una prueba:

    SKIPPY_TIMING=1 ./iniciar 2>tiempos.log

Los valores MSC indican ciclos de refresco del servidor X. No miden por sí solos lo que llega físicamente a la pantalla.

## Procedencia y licencia

Basado en https://github.com/felixfung/skippy-xd/commit/455b3ebcdfd67a2fa1d0315a68c547e3bfa3b2bd. La numeración v1.0.0 corresponde a la edición pública de DeQ Industries. version.txt conserva el identificador original del código de partida. Se conservan los avisos originales y la licencia GNU GPL en COPYING. Los cambios locales afectan al renderizado, temporización, gestión del foco, miniaturas, etiquetas, selección, filtros y lanzamiento. Este archivo se ha preparado para recompilar con Meson y no incluye binarios ni recetas de terceros.

## Comprobar la optimización del mosaico

Desde la carpeta del proyecto, ejecuta `./bench/run` en Linux con GCC y las dependencias de compilación. Compara el algoritmo de referencia conservado en bench/base.c con src/layout.c en 90 distribuciones sintéticas. La prueba informa de la mediana en microsegundos y las diferencias en las coordenadas y el tamaño total. No mide la apertura completa ni los fotogramas que muestra el compositor. Para evitar interrumpir equipos más lentos se puede ampliar el tiempo máximo en bench/run.
