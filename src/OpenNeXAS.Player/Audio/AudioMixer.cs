using NVorbis;

namespace OpenNeXAS.Player.Audio;

/// <summary>
/// Software mixer for Ogg Vorbis tracks and 16-bit PCM WAVE ones (a movie's sound, decoded by the
/// core), output as interleaved 44.1 kHz stereo floats.
/// Platform heads pull samples with <see cref="Read"/> from their audio callback.
/// </summary>
public sealed class AudioMixer : IDisposable
{
    public const int SampleRate = 44100;
    public const int Channels = 2;

    private readonly Dictionary<string, Track> _tracks = new();
    private readonly object _lock = new();

    public float MasterVolume { get; set; } = 1f;

    /// <summary>Starts a track on a named channel, replacing what was playing there.</summary>
    public void Play(string channel, byte[] data, float volume, bool loop, int fadeInMs = 0)
    {
        Track track;
        try
        {
            track = new Track(data, volume, loop, fadeInMs);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"[Audio] cannot decode {channel}: {ex.Message}");
            return;
        }
        lock (_lock)
        {
            if (_tracks.Remove(channel, out var old)) old.Dispose();
            _tracks[channel] = track;
        }
    }

    /// <summary>Changes the volume of what is playing on a channel over fadeMs (no effect when nothing is).</summary>
    public void SetVolume(string channel, float volume, int fadeMs = 0)
    {
        lock (_lock)
            if (_tracks.TryGetValue(channel, out var track)) track.SetVolume(volume, fadeMs);
    }

    public void Stop(string channel, int fadeOutMs = 0)
    {
        lock (_lock)
        {
            if (!_tracks.TryGetValue(channel, out var track)) return;
            if (fadeOutMs <= 0)
            {
                _tracks.Remove(channel);
                track.Dispose();
            }
            else track.FadeOut(fadeOutMs);
        }
    }

    public void StopAll()
    {
        lock (_lock)
        {
            foreach (var t in _tracks.Values) t.Dispose();
            _tracks.Clear();
        }
    }

    public bool IsPlaying(string channel)
    {
        lock (_lock) return _tracks.ContainsKey(channel);
    }

    /// <summary>Fills the buffer with interleaved stereo samples; always returns its full length.</summary>
    public int Read(Span<float> buffer)
    {
        buffer.Clear();
        lock (_lock)
        {
            List<string>? finished = null;
            foreach (var (name, track) in _tracks)
            {
                if (!track.MixInto(buffer, MasterVolume))
                    (finished ??= new()).Add(name);
            }
            if (finished != null)
                foreach (var name in finished)
                    if (_tracks.Remove(name, out var t)) t.Dispose();
        }
        for (int i = 0; i < buffer.Length; i++)
            buffer[i] = Math.Clamp(buffer[i], -1f, 1f);
        return buffer.Length;
    }

    public void Dispose() => StopAll();

    /// <summary>Samples as floats in -1..1, interleaved.</summary>
    private interface ISource : IDisposable
    {
        int Channels { get; }
        int SampleRate { get; }
        int Read(float[] buffer, int offset, int count);
        void Rewind();
    }

    private sealed class VorbisSource(byte[] ogg) : ISource
    {
        private readonly VorbisReader _reader = new(new MemoryStream(ogg), true);
        public int Channels => _reader.Channels;
        public int SampleRate => _reader.SampleRate;
        public int Read(float[] buffer, int offset, int count) => _reader.ReadSamples(buffer, offset, count);
        public void Rewind() => _reader.SamplePosition = 0;
        public void Dispose() => _reader.Dispose();
    }

    /// <summary>A RIFF WAVE of 16-bit PCM ("fmt " then "data").</summary>
    private sealed class WaveSource : ISource
    {
        private readonly byte[] _data;
        private readonly int _start, _end;
        private int _pos;
        public int Channels { get; }
        public int SampleRate { get; }

        public WaveSource(byte[] data)
        {
            _data = data;
            int pos = 12;
            while (pos + 8 <= data.Length)
            {
                string id = System.Text.Encoding.ASCII.GetString(data, pos, 4);
                int size = BitConverter.ToInt32(data, pos + 4);
                if (id == "fmt ")
                {
                    if (BitConverter.ToInt16(data, pos + 8) != 1 || BitConverter.ToInt16(data, pos + 22) != 16)
                        throw new InvalidDataException("not 16-bit PCM");
                    Channels = BitConverter.ToInt16(data, pos + 10);
                    SampleRate = BitConverter.ToInt32(data, pos + 12);
                }
                else if (id == "data")
                {
                    _start = pos + 8;
                    _end = Math.Min(data.Length, _start + size);
                    break;
                }
                pos += 8 + size + (size & 1);
            }
            if (Channels <= 0 || SampleRate <= 0 || _end <= _start) throw new InvalidDataException("no PCM data");
            _pos = _start;
        }

        public int Read(float[] buffer, int offset, int count)
        {
            int n = Math.Min(count, (_end - _pos) / 2);
            for (int i = 0; i < n; i++, _pos += 2)
                buffer[offset + i] = (short)(_data[_pos] | (_data[_pos + 1] << 8)) / 32768f;
            return n;
        }

        public void Rewind() => _pos = _start;
        public void Dispose() { }
    }

    private sealed class Track : IDisposable
    {
        private readonly ISource _reader;
        private readonly int _channels;
        private readonly double _step;
        private readonly bool _loop;
        public float Volume { get; private set; }
        private float _volumeTarget, _volumeStep;

        public void SetVolume(float volume, int fadeMs)
        {
            _volumeTarget = volume;
            if (fadeMs <= 0) Volume = volume;
            else _volumeStep = Math.Abs(volume - Volume) / Math.Max(1f, fadeMs * SampleRate / 1000f);
        }
        private readonly float[] _chunk;
        private int _chunkLength, _chunkPos;

        private float _curL, _curR, _nextL, _nextR;
        private double _frac;
        private bool _ended;

        private float _gain, _gainTarget, _gainStep;

        public Track(byte[] data, float volume, bool loop, int fadeInMs)
        {
            bool wave = data.Length > 12 && data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F';
            _reader = wave ? new WaveSource(data) : new VorbisSource(data);
            _channels = Math.Max(1, _reader.Channels);
            _step = (double)_reader.SampleRate / SampleRate;
            _loop = loop;
            Volume = _volumeTarget = volume;
            _chunk = new float[4096 * _channels];

            _gainTarget = 1f;
            if (fadeInMs > 0)
            {
                _gain = 0f;
                _gainStep = 1f / (fadeInMs * SampleRate / 1000f);
            }
            else _gain = 1f;

            ReadFrame(out _curL, out _curR);
            ReadFrame(out _nextL, out _nextR);
        }

        public void FadeOut(int ms)
        {
            _gainTarget = 0f;
            _gainStep = 1f / Math.Max(1f, ms * SampleRate / 1000f);
        }

        /// <summary>False once the track has finished and can be removed.</summary>
        public bool MixInto(Span<float> buffer, float master)
        {
            for (int i = 0; i + 1 < buffer.Length; i += 2)
            {
                if (_ended) return false;
                if (Volume != _volumeTarget)
                    Volume = Volume < _volumeTarget
                        ? Math.Min(_volumeTarget, Volume + _volumeStep)
                        : Math.Max(_volumeTarget, Volume - _volumeStep);
                float vol = Volume * master;

                if (_gain != _gainTarget)
                {
                    _gain = _gain < _gainTarget
                        ? Math.Min(_gainTarget, _gain + _gainStep)
                        : Math.Max(_gainTarget, _gain - _gainStep);
                    if (_gain <= 0f && _gainTarget <= 0f) return false;
                }

                float f = (float)_frac;
                float g = vol * _gain;
                buffer[i] += (_curL + (_nextL - _curL) * f) * g;
                buffer[i + 1] += (_curR + (_nextR - _curR) * f) * g;

                _frac += _step;
                while (_frac >= 1.0)
                {
                    _frac -= 1.0;
                    _curL = _nextL;
                    _curR = _nextR;
                    ReadFrame(out _nextL, out _nextR);
                }
            }
            return !_ended;
        }

        private bool ReadFrame(out float left, out float right)
        {
            if (_chunkPos >= _chunkLength)
            {
                _chunkLength = _reader.Read(_chunk, 0, _chunk.Length);
                _chunkPos = 0;
                if (_chunkLength <= 0 && _loop)
                {
                    _reader.Rewind();
                    _chunkLength = _reader.Read(_chunk, 0, _chunk.Length);
                }
                if (_chunkLength <= 0)
                {
                    left = right = 0f;
                    _ended = true;
                    return false;
                }
            }
            left = _chunk[_chunkPos];
            right = _channels > 1 ? _chunk[_chunkPos + 1] : left;
            _chunkPos += _channels;
            return true;
        }

        public void Dispose() => _reader.Dispose();
    }
}
