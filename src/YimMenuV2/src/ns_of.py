import re
lines=open(r'game\gta\Natives.hpp',encoding='utf-8',errors='ignore').read().split('\n')
ns=None; where={}
want=['GET_HASH_KEY','REQUEST_MODEL','HAS_MODEL_LOADED','SET_MODEL_AS_NO_LONGER_NEEDED','CREATE_VEHICLE','SET_VEHICLE_NUMBER_PLATE_TEXT','SET_PED_INTO_VEHICLE','SET_VEHICLE_ON_GROUND_PROPERLY','GET_ENTITY_COORDS','GET_ENTITY_HEADING','SET_ENTITY_VISIBLE','GET_VEHICLE_PED_IS_IN','PLAYER_PED_ID','PLAYER_ID','GET_ENTITY_MODEL','SET_CARGOBOB_PICKUP_ROPE_DAMPING_MULTIPLIER']
for i,l in enumerate(lines):
    m=re.match(r'namespace (\w+)',l)
    if m: ns=m.group(1); continue
    for w in want:
        if ('FORCEINLINE constexpr' in l) and (' '+w+'(') in l:
            where.setdefault(w,[]).append((ns,i+1))
for w in want: print(w, where.get(w))
