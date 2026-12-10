// Renders a XAML snippet that uses DockTheme.xaml to a PNG, for eyeballing style changes:
//   dotnet run --project tools/wpf-preview -- tools\wpf-preview\preview.xaml preview.png [#RRGGBB]
// The optional colour is the game's accent (DockTheme.SetAccent).
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using DockUi;
namespace DockPreview;
public partial class App : Application {
  void OnStartup(object s, StartupEventArgs e) {
    if (e.Args.Length > 2) DockTheme.SetAccent(DockTheme.ParseAccent(e.Args[2]), animate: false);
    var root = (FrameworkElement)System.Windows.Markup.XamlReader.Parse(File.ReadAllText(e.Args[0]));
    var w = new Window { Content = root, SizeToContent = SizeToContent.WidthAndHeight,
                         WindowStyle = WindowStyle.None, Left = -6000, ShowInTaskbar = false };
    w.Show();
    w.UpdateLayout();
    var bmp = new RenderTargetBitmap((int)root.ActualWidth, (int)root.ActualHeight, 96, 96, PixelFormats.Pbgra32);
    bmp.Render(root);
    var enc = new PngBitmapEncoder(); enc.Frames.Add(BitmapFrame.Create(bmp));
    using (var f = File.Create(e.Args[1])) enc.Save(f);
    Shutdown(0);
  }
}
