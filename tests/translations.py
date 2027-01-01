"""Check both languages, including strings selected dynamically by GTK."""
import ast
import os
from pathlib import Path
import runpy

root = Path(__file__).resolve().parents[1]
for lang in ('es_ES.UTF-8', 'es-MX:en', 'en_US.UTF-8', 'C'):
    os.environ['LANGUAGE'] = lang
    module = runpy.run_path(str(root/'idiomas.py'))
    tr = module['tr']
    required = {'Teclado','Ratón','Capturar…','Quitar','Guardar','Probar',
                'Restaurar valores originales','Escritorios','Cubo','Deslizamiento',
                'Cortinilla','Doble rebote al llegar al borde','Triple búfer para el cubo'}
    for path in ('ajustes','atajos.py'):
        for node in ast.walk(ast.parse((root/path).read_text())):
            if isinstance(node, ast.Call) and getattr(node.func,'id','') == 'tr':
                if isinstance(node.args[0],ast.Constant):
                    required.add(node.args[0].value)
    for source in required:
        english = module['EN'][source]
        assert english.strip() and source.count('{}') == english.count('{}'), source
        assert tr(source) == (source if lang.startswith('es') else english), source
    print(lang, len(required))
