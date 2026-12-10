// Capsule rounding: half the element's height. WPF draws an oversized CornerRadius (like 999)
// as a squashed ellipse rather than a pill, so capsules bind to their height instead:
//
//   CornerRadius="{Binding ActualHeight, RelativeSource={RelativeSource Self},
//                  Converter={x:Static dock:Capsule.Radius}}"

using System.Globalization;
using System.Windows;
using System.Windows.Data;

namespace DockUi;

public sealed class Capsule : IValueConverter
{
    public static readonly Capsule Radius = new();

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture) =>
        new CornerRadius(value is double h && h > 0 ? h / 2 : 0);

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) =>
        Binding.DoNothing;
}
