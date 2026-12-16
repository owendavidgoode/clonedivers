// Local pipe. Each request is width, height, DXGI format (83=BC5, 98=BC7), then one level of RGBA8.
using System;
using System.Buffers.Binary;
using System.IO;
using System.Threading.Tasks;

using var input = new BinaryReader(Console.OpenStandardInput());
using var output = new BinaryWriter(Console.OpenStandardOutput());
while (true)
{
    int width = input.ReadInt32();
    if (width == 0) break;
    int height = input.ReadInt32();
    int format = input.ReadInt32();
    byte[] rgba = input.ReadBytes(checked(width * height * 4));
    byte[] data = format switch
    {
        83 => EncodeBc5(rgba, width, height),
        98 => Mode6.Encode(rgba, width, height),
        _ => throw new InvalidDataException($"Unsupported DXGI format: {format}")
    };
    output.Write(data);
    output.Flush();
}

static byte[] EncodeBc5(byte[] src, int width, int height)
{
    int cols = (width + 3) / 4, rows = (height + 3) / 4;
    var bytes = new byte[cols * rows * 16];
    Parallel.For(0, rows, y =>
    {
        Span<byte> ch = stackalloc byte[16];
        for (int x = 0; x < cols; ++x)
        {
            var block = bytes.AsSpan((y * cols + x) * 16, 16);
            for (int c = 0; c < 2; ++c)
            {
                byte lo = 255, hi = 0;
                for (int i = 0; i < 16; ++i)
                {
                    int off = 4 * (Math.Min(height - 1, y * 4 + i / 4) * width + Math.Min(width - 1, x * 4 + i % 4)) + c;
                    byte v = src[off];
                    ch[i] = v;
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
                ulong packed = hi | ((ulong)lo << 8);
                if (hi > lo)
                {
                    int span = hi - lo;
                    for (int i = 0; i < 16; ++i)
                    {
                        int step = ((hi - ch[i]) * 7 + span / 2) / span;
                        ulong idx = step == 0 ? 0UL : step == 7 ? 1UL : (ulong)(step + 1);
                        packed |= idx << (16 + 3 * i);
                    }
                }
                BinaryPrimitives.WriteUInt64LittleEndian(block.Slice(c * 8, 8), packed);
            }
        }
    });
    return bytes;
}
