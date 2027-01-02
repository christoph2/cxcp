Import("env")

board = env.BoardConfig()
mcu = board.get("build.mcu", "").lower()

if mcu in ("esp32s2", "esp32s3", "esp32c3"):
    flags = board.get("build.extra_flags", [])
    if isinstance(flags, str):
        flags = [flags]
    flags = [token for item in flags for token in item.split()]
    cdc_defined = any(
        flag == "-DARDUINO_USB_CDC_ON_BOOT"
        or flag.startswith("-DARDUINO_USB_CDC_ON_BOOT=")
        for flag in flags
    )
    mode_defined = any(
        flag == "-DARDUINO_USB_MODE" or flag.startswith("-DARDUINO_USB_MODE=")
        for flag in flags
    )
    if not cdc_defined:
        env.Append(CPPDEFINES=[("ARDUINO_USB_CDC_ON_BOOT", 1)])
        if mcu in ("esp32s3", "esp32c3") and not mode_defined:
            env.Append(CPPDEFINES=[("ARDUINO_USB_MODE", 1)])
