"""Builds iris_prototype_colab.ipynb: a self-contained notebook that writes the package
with %%writefile cells, so it runs in Colab with no upload of the code."""
import glob
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def md(text):
    return {"cell_type": "markdown", "metadata": {}, "source": text.strip("\n").splitlines(True)}


def code(text):
    return {"cell_type": "code", "metadata": {}, "execution_count": None, "outputs": [],
            "source": text.strip("\n").splitlines(True)}


def writefile(rel):
    src = open(os.path.join(ROOT, rel), encoding="utf-8").read()
    return code(f"%%writefile {rel}\n{src}")


cells = [md("""
# Прототип аналізу райдужки → JSON-паспорт

Пайплайн повторює те, що буде на телефоні: **MediaPipe Face Landmarker** (той самий `.task`, що на iOS і Android), далі **OpenCV**: обрізання, перевірка якості, сегментація Даугмана, баланс білого за білком, розгортка «гумовий лист», злиття кадрів і ознаки. На виході `iris-passport/1` JSON, який іде на сервер до Grok або DeepSeek замість фото.

1. Запустіть клітинки по черзі (Runtime → Run all).
2. Розділ «Свої фото» дозволяє завантажити кадри ока. Найкраще 3–8 кадрів одного ока з основної камери, 10–15 см, рівне бокове світло без спалаху.
"""),
         code("!pip -q install mediapipe opencv-python-headless jsonschema\n!mkdir -p iris_pipeline tools tests samples models")]

cells.append(md("## Код пайплайна\nЦі клітинки записують пакет `iris_pipeline` на диск Colab. Усі пороги зібрано в `config.py`."))
for f in ["iris_pipeline/config.py", "iris_pipeline/__init__.py", "iris_pipeline/__main__.py",
          "iris_pipeline/circles.py", "iris_pipeline/localize.py", "iris_pipeline/segment.py",
          "iris_pipeline/normalize.py", "iris_pipeline/features.py", "iris_pipeline/pipeline.py",
          "iris_pipeline/debug.py", "tools/synthetic_eye.py", "tests/test_synthetic.py",
          "passport.schema.json"]:
    cells.append(writefile(f))

cells += [
    md("## Перевірка на синтетичних очах\nЧотири типи райдужки з відомими ознаками у трьох розмірах. Очікуваний результат: `FAILURES: none`."),
    code("!python tools/synthetic_eye.py samples/synthetic\n"
         "!python tools/synthetic_eye.py samples/synthetic --iris-r 330\n"
         "!python tools/synthetic_eye.py samples/synthetic --iris-r 160 --frames 3\n"
         "!python tools/synthetic_eye.py samples/synthetic --iris-r 75 --frames 2 --variant brown_stream\n"
         "!python tests/test_synthetic.py 2>&1 | grep -v -E '^(INFO|W0000|I0000)'"),
    md("## Як це виглядає\nЗліва сегментація (зелене коло — лімб, червоне — зіниця, затемнено те, що не враховується). "
       "Справа розгорнута райдужка: по горизонталі години 12→12, по вертикалі від зіниці до лімба. "
       "Жовта лінія — комірцеве кільце, червоні кола — лакуни, фіолетові — пігментні плями."),
    code('''
import glob, json, cv2
import matplotlib.pyplot as plt
from iris_pipeline import analyze, to_json
from iris_pipeline.debug import overlay, strip_view

def show(results):
    for r in results:
        if not r.passport:
            print(r.side, "-> кадри відхилено:", r.rejected); continue
        fig, ax = plt.subplots(1, 2, figsize=(16, 4), gridspec_kw={"width_ratios": [1, 3]})
        ax[0].imshow(cv2.cvtColor(overlay(r.debug["seg"]), cv2.COLOR_BGR2RGB)); ax[0].set_title(r.side); ax[0].axis("off")
        ax[1].imshow(cv2.cvtColor(strip_view(r.debug["strip"], r.debug["valid"], r.passport), cv2.COLOR_BGR2RGB))
        ax[1].set_xticks([i * r.debug["strip"].shape[1] / 12 for i in range(13)]); ax[1].set_xticklabels([12] + list(range(1, 13)))
        ax[1].set_yticks([]); plt.show()

passport, results = analyze(right=sorted(glob.glob("samples/synthetic/blue_mixed_r260_*.jpg")), keep_debug=True)
show(results)
print(to_json(passport))
'''),
    md("## Свої фото\nЗавантажте кадри. У назві файлу має бути `left` або `right`, наприклад `right_1.jpg` чи `left_2.jpg`. "
       "Якщо на фото все обличчя, назвіть файл `face_….jpg`. Для фронтальної камери (селфі) поставте `MIRRORED = True`."),
    code('''
from google.colab import files
uploaded = files.upload()
MIRRORED = False
names = list(uploaded)
left = [n for n in names if "left" in n.lower()]
right = [n for n in names if "right" in n.lower()]
face = [n for n in names if "face" in n.lower()]
passport, results = analyze(left=left, right=right, face=face, mirrored=MIRRORED, keep_debug=True)
show(results)
print(to_json(passport))
open("passport.json", "w", encoding="utf-8").write(to_json(passport))
'''),
    code('''
# перевірка паспорта схемою, яку прийматиме сервер
import jsonschema
jsonschema.validate(passport, json.load(open("passport.schema.json")))
print("паспорт відповідає схемі iris-passport/1")
files.download("passport.json")
'''),
]

for i, c in enumerate(cells):
    c["id"] = f"cell-{i:02d}"

nb = {"cells": cells, "metadata": {"kernelspec": {"name": "python3", "display_name": "Python 3"},
                                   "language_info": {"name": "python"}, "colab": {"provenance": []}},
      "nbformat": 4, "nbformat_minor": 5}
out = os.path.join(ROOT, "iris_prototype_colab.ipynb")
json.dump(nb, open(out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print("wrote", out)
