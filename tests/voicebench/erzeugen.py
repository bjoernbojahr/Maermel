# Erzeugt die Testsamples für voicebench (keine Zusatzbibliotheken nötig):
#   stereo16.wav – 8 s Stereo, 16 Bit, 48 kHz
#   mono24.wav   – 8 s Mono, 24 Bit, 48 kHz
# Inhalt: zwei Sinustöne plus leises Rauschen (fester Startwert, damit die Dateien immer gleich ausfallen)
import wave, struct, math, random
random.seed(7)
def write(name, channels, bits, seconds, rate=48000):
    n = int(seconds * rate)
    frames = bytearray()
    for i in range(n):
        for c in range(channels):
            t = i / rate
            v = 0.3*math.sin(2*math.pi*(220+c*3)*t) + 0.15*math.sin(2*math.pi*661*t) + 0.05*(random.random()*2-1)
            if bits == 16:
                frames += struct.pack('<h', int(v*32767))
            else:
                frames += struct.pack('<i', int(v*8388607))[0:3]
    w = wave.open(name, 'wb'); w.setnchannels(channels); w.setsampwidth(bits//8); w.setframerate(rate)
    w.writeframes(bytes(frames)); w.close()
write('stereo16.wav', 2, 16, 8.0)
write('mono24.wav', 1, 24, 8.0)
