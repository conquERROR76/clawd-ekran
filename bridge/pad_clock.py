"""ClawdPad wall clock, independent of Windows regional settings."""
from datetime import datetime, timedelta, timezone
from functools import lru_cache
from zoneinfo import ZoneInfo, available_timezones

DEFAULT_ZONE = "Europe/Istanbul"


@lru_cache(maxsize=1)
def zones():
    return tuple(sorted(z for z in available_timezones() if z not in ("localtime", "Factory")))


def display_time(settings, instant=None):
    utc = instant or datetime.now(timezone.utc)
    name = settings.get("timezone", DEFAULT_ZONE)
    if name not in zones():
        name = DEFAULT_ZONE
    zone = ZoneInfo(name)
    local = utc.astimezone(zone)
    if settings.get("dst_enabled"):
        return local
    # Some locations (notably Dublin) use negative DST in winter.
    basis = min(datetime(local.year, m, 15, 12, tzinfo=zone).utcoffset()
                for m in (1, 7))
    if name == DEFAULT_ZONE:
        basis = timedelta(hours=3)
    return utc.astimezone(timezone(basis))


def preview(settings):
    now = display_time(settings)
    offset = now.strftime("%z")
    return f"{now:%d.%m.%Y · %H:%M:%S}  UTC{offset[:3]}:{offset[3:]}"
