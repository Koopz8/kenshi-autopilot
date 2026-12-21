# kb-obs-meitou.py - add a "Meitou" window capture (MeitouClient.exe, matched by
# executable) under the Kenshi game capture in a Kenshi Bets scene collection.
# Both stay visible: whichever game isn't running is simply empty.
# Run with OBS closed (OBS rewrites the collection on exit).
#   python kb-obs-meitou.py <collection.json> [...]
import json, sys, uuid
for path in sys.argv[1:]:
    d = json.load(open(path, encoding='utf-8'))
    if any(s['name'] == 'Meitou' for s in d['sources']):
        print(path, ': already has Meitou'); continue
    u = str(uuid.uuid4())
    src = {"versioned_id": "window_capture", "id": "window_capture", "name": "Meitou", "uuid": u,
           "settings": {"window": "Meitou:Meitou:MeitouClient.exe", "priority": 2, "method": 2,
                        "cursor": False, "client_area": True, "compatibility": False},
           "enabled": True, "flags": 0, "volume": 1.0, "balance": 0.5, "mixers": 255,
           "sync": 0, "monitoring_type": 0, "muted": False, "private_settings": {},
           "push-to-mute": False, "push-to-mute-delay": 0, "push-to-talk": False,
           "push-to-talk-delay": 0, "hotkeys": {}, "deinterlace_mode": 0,
           "deinterlace_field_order": 0, "prev_ver": 503316483}
    d['sources'].append(src)
    for s in d['sources']:
        if s['id'] != 'scene': continue
        items = s['settings']['items']
        kid = next((i for i, it in enumerate(items) if it['name'] == 'Kenshi'), 0)
        nid = s['settings'].get('id_counter', len(items)) + 1
        s['settings']['id_counter'] = nid
        it = dict(items[kid]); it.update({"name": "Meitou", "source_uuid": u, "id": nid, "visible": True, "locked": True})
        items.insert(kid, it)   # first in the list = drawn below Kenshi
    json.dump(d, open(path, 'w', encoding='utf-8'), indent=4)
    print(path, ': added Meitou capture')
