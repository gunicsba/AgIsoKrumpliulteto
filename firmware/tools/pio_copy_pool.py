# PlatformIO only embeds files from inside the project: copy the pool of the repo here before the build.
import os
import shutil

Import("env")  # noqa: F821

project = env.subst("$PROJECT_DIR")  # noqa: F821
source = os.path.join(project, "..", "pool", "krumpliulteto.iop")
target = os.path.join(project, "generated", "krumpliulteto.iop")
os.makedirs(os.path.dirname(target), exist_ok=True)
with open(source, "rb") as f:
    data = f.read()
if not os.path.exists(target) or open(target, "rb").read() != data:
    shutil.copyfile(source, target)
