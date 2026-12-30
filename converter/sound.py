"""Turns WAV files into short, small mono sounds the 3DS can play."""
import array
import sys
import wave

RATE = 22050


class SoundError(Exception):
    pass


def read_wav(path, longest=1.2):
    """Returns 16-bit mono samples at RATE, cut to `longest` seconds."""
    try:
        with wave.open(path, "rb") as source:
            channels, width, rate, frames = source.getparams()[:4]
            raw = source.readframes(min(frames, int(rate * longest)))
    except (wave.Error, EOFError, OSError) as problem:
        raise SoundError("%s: %s" % (path, problem))
    if width == 2:
        samples = array.array("h", raw[:len(raw) // 2 * 2])
        if sys.byteorder == "big":
            samples.byteswap()
    elif width == 1:
        samples = array.array("h", ((b - 128) << 8 for b in raw))
    elif width in (3, 4):
        samples = array.array("h", (int.from_bytes(raw[i + width - 2:i + width], "little", signed=True)
                                    for i in range(0, len(raw) // width * width, width)))
    else:
        raise SoundError("%s: unusual sample size" % path)
    if channels > 1:
        parts = [samples[c::channels] for c in range(channels)]
        samples = array.array("h", (sum(group) // channels for group in zip(*parts)))
    if not samples:
        raise SoundError("%s is empty" % path)
    return tidy(resample(samples, rate))


def resample(samples, rate):
    """Averages the old samples under each new one, which also softens hiss."""
    if rate == RATE:
        return samples
    step, count = rate / RATE, int(len(samples) * RATE / rate)
    out, last = array.array("h"), len(samples)
    for i in range(count):
        start = int(i * step)
        stop = min(last, max(start + 1, int((i + 1) * step)))
        out.append(sum(samples[start:stop]) // (stop - start))
    return out


def tidy(samples):
    """Drops silence from the end and fades out so cuts don't click."""
    end = len(samples)
    while end > 64 and abs(samples[end - 1]) < 200:
        end -= 1
    samples = samples[:end]
    fade = min(len(samples), RATE // 50)
    for i in range(fade):
        at = len(samples) - 1 - i
        samples[at] = samples[at] * i // fade
    return samples


def to_bytes(samples):
    if sys.byteorder == "big":
        samples = array.array("h", samples)
        samples.byteswap()
    return samples.tobytes()
