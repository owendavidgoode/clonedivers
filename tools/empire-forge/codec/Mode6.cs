using System;
using System.Buffers.Binary;
using System.Numerics;
using System.Threading.Tasks;

// One RGBA line per 4x4 block. Used only for new levels, never to transcode
// existing BC7 payloads. Mode 6 shares one low bit across each RGBA endpoint.
static class Mode6
{
    static Vector4 Farthest(Span<Vector4> pixels, Vector4 origin)
    {
        float best = -1;
        Vector4 result = default;
        foreach (var p in pixels)
        {
            float d = Vector4.DistanceSquared(p, origin);
            if (d > best) { result = p; best = d; }
        }
        return result;
    }

    static ulong Endpoint(Vector4 p)
    {
        ulong bits = 0;
        int odd = 0;
        for (int c = 0; c < 4; ++c)
        {
            int value = (int)p[c];
            bits |= (ulong)(value >> 1) << (14 * c);
            odd += value & 1;
        }
        // Preserve opaque / cutout alpha exactly.
        return bits | ((p.W == 255 || (p.W != 0 && odd >= 2)) ? 1UL << 56 : 0);
    }

    public static byte[] Encode(byte[] src, int width, int height)
    {
        int cols = (width + 3) / 4, rows = (height + 3) / 4;
        var bytes = new byte[cols * rows * 16];
        Parallel.For(0, rows, y => {
            Span<Vector4> px = stackalloc Vector4[16];
            for (int x = 0; x < cols; ++x)
            {
                for (int i = 0; i < 16; ++i)
                {
                    int offset = 4 * (Math.Min(height - 1, y * 4 + i / 4) * width
                                      + Math.Min(width - 1, x * 4 + i % 4));
                    px[i] = new Vector4(src[offset], src[offset+1], src[offset+2], src[offset+3]);
                }
                var a = Farthest(px, px[0]);
                var b = Farthest(px, a);
                if (Vector4.DistanceSquared(px[0], a) > Vector4.DistanceSquared(px[0], b))
                    (a,b) = (b,a);
                var axis = (b - a) * (15f / Math.Max(1, Vector4.DistanceSquared(a, b)));
                ulong indices = 0;
                for (int i = 0; i < 16; i++)
                {
                    int index = (int)(Vector4.Dot(px[i] - a, axis) + 0.5f);
                    indices |= (ulong)Math.Clamp(index, 0, i == 0 ? 7 : 15) << (4 * i);
                }
                ulong left = Endpoint(a), right = Endpoint(b);
                var block = bytes.AsSpan((y * cols + x) * 16, 16);
                BinaryPrimitives.WriteUInt64LittleEndian(block, 64 | (left << 7) | (right << 14));
                // Pixel zero has three index bits immediately after p1.
                BinaryPrimitives.WriteUInt64LittleEndian(block[8..],
                    (indices & ~15UL) | ((indices & 7) << 1) | (right >> 56));
            }
        });
        return bytes;
    }
}
