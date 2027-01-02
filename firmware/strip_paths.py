Import("env")
import os


def _prefix_flags():
    home_raw = os.path.expanduser("~")
    proj_raw = env.subst("$PROJECT_DIR")
    pio_raw = os.environ.get("PLATFORMIO_CORE_DIR", os.path.join(home_raw, ".platformio"))

    mappings = [
        (pio_raw, "/pio"),
        (home_raw, "/b"),
        (proj_raw, "/s"),
    ]
    flags = []
    seen = set()
    for src, dst in mappings:
        for variant in (src.replace("\\", "/"), src.replace("/", "\\")):
            for opt in ("-ffile-prefix-map", "-fmacro-prefix-map"):
                flag = f"{opt}={variant}={dst}"
                if flag not in seen:
                    seen.add(flag)
                    flags.append(flag)
    return flags


env.Append(CCFLAGS=_prefix_flags())
