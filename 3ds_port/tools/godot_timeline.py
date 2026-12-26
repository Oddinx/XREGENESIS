"""Read the value and method tracks needed by the final encounter and credits."""
import math
import re
from bisect import bisect_right
from dataclasses import dataclass


@dataclass
class Track:
    times: tuple
    values: list
    transitions: tuple
    discrete: bool
    interpolation: int = 1
    loop_length: float = 0.0

    def key(self, index):
        if self.loop_length:
            cycle, frame = divmod(index, len(self.times))
            return self.times[frame] + cycle * self.loop_length, self.values[frame]
        index = max(0, min(index, len(self.times) - 1))
        return self.times[index], self.values[index]

    def sample(self, time):
        if self.loop_length:
            time %= self.loop_length
        index = bisect_right(self.times, time + 1e-7) - 1
        if not self.loop_length:
            index = max(0, index)
        start, value = self.key(index)
        end, target = self.key(index + 1)
        if self.discrete or not self.interpolation or end <= start or time <= start:
            return value
        t = ease(max(0, min((time - start) / (end - start), 1)), self.transitions[index])
        if self.interpolation == 2:
            before, previous = self.key(index - 1)
            after, following = self.key(index + 2)
            if isinstance(value, tuple):
                return tuple(cubic(a, b, c, d, t, before - start, end - start, after - start)
                             for a, b, c, d in zip(previous, value, target, following))
            return cubic(previous, value, target, following, t, before - start, end - start, after - start)
        if isinstance(value, tuple):
            return tuple(a + (b - a) * t for a, b in zip(value, target))
        return value + (target - value) * t


def cubic(pre, start, end, post, weight, pre_time, end_time, post_time):
    def lerp(a, b, t):
        return a + (b - a) * t

    time = end_time * weight
    a = lerp(pre, start, (time - pre_time) / -pre_time if pre_time else 0)
    b = lerp(start, end, time / end_time if end_time else 0.5)
    c = lerp(end, post, (time - end_time) / (post_time - end_time) if post_time != end_time else 1)
    d = lerp(a, b, (time - pre_time) / (end_time - pre_time) if end_time != pre_time else 0)
    e = lerp(b, c, time / post_time if post_time else 1)
    return lerp(d, e, time / end_time if end_time else 0.5)


def ease(t, curve):
    if curve < 0:
        return math.pow(2 * t, -curve) / 2 if t < .5 else 1 - math.pow(2 - 2 * t, -curve) / 2
    if curve == 0:
        return 0
    return 1 - math.pow(1 - t, 1 / curve) if curve < 1 else math.pow(t, curve)


def property_value(raw, key, default=None):
    match = re.search(rf'^{re.escape(key)} = ([^\n]+)', raw, re.M)
    return match[1] if match else default


def numbers(value):
    return tuple(map(float, value[value.index('(') + 1:value.rindex(')')].split(',')))


def read_tracks(animation):
    tracks, events = {}, []
    loop_length = float(property_value(animation, 'length', '1')) if property_value(animation, 'loop_mode') == '1' else 0
    for block in re.split(r'(?=^tracks/\d+/type)', animation, flags=re.M)[1:]:
        if '/enabled = false' in block:
            continue
        path = re.search(r'/path = NodePath\("([^"]+)"\)', block)[1]
        times = numbers(re.search(r'"times": ([^\n]+),', block)[1])
        if '/type = "method"' in block:
            names = re.findall(r'"method": &"([^"]+)"', block)
            assert len(times) == len(names)
            events.extend(zip(times, names))
        elif '/type = "value"' in block:
            raw = re.search(r'"values": \[(.*?)\]\n}', block, re.S)[1]
            tokens = re.findall(r'(?:Vector2|Color)\([^)]+\)|&?"[^"\n]*"|[^,\s]+', raw)
            values = [numbers(token) if '(' in token else token.strip('&"') if '"' in token
                      else token == 'true' if token in ('true', 'false') else float(token) for token in tokens]
            assert len(times) == len(values), path
            transitions = numbers(re.search(r'"transitions": ([^\n]+),', block)[1])
            discrete = not isinstance(values[0], (tuple, float)) or path.endswith(':frame') or '"update": 1' in block
            interpolation = int(re.search(r'/interp = (\d+)', block)[1])
            wrap = loop_length if '/loop_wrap = true' in block else 0.0
            tracks[path] = Track(times, values, transitions, discrete, interpolation, wrap)
    return tracks, events


def sample(tracks, name, time, default):
    track = tracks.get(name)
    return default if track is None else track.sample(time)
