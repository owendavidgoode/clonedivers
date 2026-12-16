// Local pipe. Each request is width, height, DXGI format, then one level of RGBA8.
using System;
using System.IO;
using BCnEncoder.Encoder;
using BCnEncoder.Shared;

using var input = new BinaryReader(Console.OpenStandardInput());
using var output = new BinaryWriter(Console.OpenStandardOutput());
while (true)
{
    int width = input.ReadInt32();
    if (width == 0) break;
    int height = input.ReadInt32();
    var format = input.ReadInt32() switch {
        83 => CompressionFormat.Bc5,
        98 => CompressionFormat.Bc7,
        _ => throw new InvalidDataException()
    };
    var encoder = new BcEncoder(format);
    encoder.OutputOptions.GenerateMipMaps = false;
    encoder.OutputOptions.Quality = CompressionQuality.Fast;
    encoder.Options.TaskCount = Math.Min(12, Environment.ProcessorCount);
    byte[] rgba = input.ReadBytes(checked(width * height * 4));
    var data = format == CompressionFormat.Bc7 ? Mode6.Encode(rgba, width, height)
        : encoder.EncodeToRawBytes(rgba, width, height, PixelFormat.Rgba32)[0];
    output.Write(data);
    output.Flush();
}
