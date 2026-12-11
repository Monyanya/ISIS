"""Select a whole physical core using Linux's actual sibling topology."""
import os
import re
import sys
from pathlib import Path

CPU = Path("/sys/devices/system/cpu")


def cpulist(raw):
    values = set()
    for item in raw.strip().split(","):
        if not item or item == "(null)":
            continue
        limits = item.split("-")
        values.update(range(int(limits[0]), int(limits[-1]) + 1))
    return values


def fmt(values):
    return ",".join(str(v) for v in sorted(values))


def layout(online, siblings, preferred=None):
    boot_core = siblings[0]
    candidates = sorted(online - boot_core)
    if not candidates:
        raise ValueError("two online physical cores are required (CPU0 and its SMT siblings serve Linux)")
    pin = candidates[0] if preferred is None else int(preferred)
    if pin not in candidates or pin > 255:
        raise ValueError("PIN_CPU must select an online CPU outside the physical core of CPU0, in 1..255")
    core = siblings[pin]
    if pin not in core or core & boot_core:
        raise ValueError("inconsistent CPU topology")
    return pin, core, online - core


def main(mode):
    online = cpulist((CPU / "online").read_text())
    siblings = {n: online & cpulist((CPU / f"cpu{n}/topology/thread_siblings_list").read_text())
                for n in online}
    pin, core, housekeeping = layout(online, siblings, os.getenv("PIN_CPU"))
    args = (f"isolcpus=domain,managed_irq,{fmt(core)} nohz_full={fmt(core)} "
            f"rcu_nocbs={fmt(core)} irqaffinity={fmt(housekeeping)}")
    if mode == "plan":
        print(f"CHN1 CPU={pin}, isolated logical CPUs={fmt(core)}, housekeeping={fmt(housekeeping)}")
        print(args)
    elif mode == "grub":
        options = Path("/proc/cmdline").read_text().split()
        if any(o.split("=")[0] in {"isolcpus", "nohz_full", "rcu_nocbs", "irqaffinity"} for o in options):
            raise ValueError("existing isolation or IRQ boot options; reconcile using the plan before editing GRUB")
        print(f'GRUB_CMDLINE_LINUX_DEFAULT="${{GRUB_CMDLINE_LINUX_DEFAULT}} {args}"')
    elif mode in ("check", "irq"):
        isolated = cpulist((CPU / "isolated").read_text())
        if not core <= isolated or isolated & siblings[0]:
            raise ValueError("core not isolated from scheduler domains; apply the plan in QUICK_START.md and reboot")
        tick = CPU / "nohz_full"
        if not tick.exists() or not core <= cpulist(tick.read_text()):
            print("Note: full tick suppression is unavailable on the selected core", file=sys.stderr)
        if mode == "check":
            print(pin)
        else:
            if len(sys.argv) != 3 or not re.fullmatch(r"[a-zA-Z0-9_.:-]{1,15}", sys.argv[2]):
                raise ValueError("irq requires the name of the lab NIC")
            dev = Path("/sys/class/net") / sys.argv[2] / "device"
            irqs = sorted(p.name for p in (dev / "msi_irqs").glob("*") if p.name.isdigit())
            if not irqs and (dev / "irq").is_file():
                irq = (dev / "irq").read_text().strip()
                if irq.isdigit() and int(irq) > 0:
                    irqs = [irq]
            if not irqs:
                print("NIC IRQs unavailable; check /proc/interrupts", file=sys.stderr)
            for irq in irqs:
                directory = Path("/proc/irq") / irq
                effective = directory / "effective_affinity_list"
                if not effective.exists():
                    effective = directory / "smp_affinity_list"
                if cpulist(effective.read_text()) & core:
                    (directory / "smp_affinity_list").write_text(fmt(housekeeping - isolated))
                if cpulist(effective.read_text()) & core:
                    raise ValueError(f"IRQ {irq} still uses the selected core")
                print(f"NIC IRQ {irq} CPUs {effective.read_text().strip()}")
    else:
        raise ValueError("expected plan, grub or check")


if __name__ == "__main__":
    try:
        main(sys.argv[1] if len(sys.argv) > 1 else "plan")
    except (OSError, ValueError, KeyError) as error:
        sys.exit(f"CPU isolation: {error}")
