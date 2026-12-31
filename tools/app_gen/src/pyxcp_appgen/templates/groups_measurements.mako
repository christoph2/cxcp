<%!
import json
%>\
<%
    daq_lists = [
        {
            "name": g["name"],
            "event_num": g["event"],
            "stim": bool(g.get("stim", False)),
            "enable_timestamps": bool(g.get("timestamps", False)),
            "measurements": [
                e for e in (
                    measurement_entry(m, measurements_map, symbol_addresses)
                    for m in g.get("measurements", [])
                ) if e is not None
            ],
            "priority": g.get("priority", 0),
            "prescaler": g.get("prescaler", 1),
        } for g in groups
    ]
    body = {
        "daq_lists": daq_lists,
        "type": "xmraw",
        "runtime_seconds": 900,
    }
%>\
${json.dumps(body, indent=4)}
