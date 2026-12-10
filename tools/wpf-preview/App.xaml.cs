// Renders a scene that uses Dock.Wpf to a PNG, for eyeballing style changes:
//   dotnet run --project tools/wpf-preview -- <scene.xaml> <out.png> [#RRGGBB] [achievements-dir title-id]
// The colour is the game's accent (DockTheme.SetAccent). An AchievementsView named
// "Achievements" is filled from the achievements folder given (e.g. Documents\nhl3on3\achievements
// 58410975); a DockToastHost named "Toasts" gets sample toasts. Animations get a moment to
// settle before the picture is taken.
using System;
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using DockUi;
namespace DockPreview;
public partial class App : Application {
  void OnStartup(object s, StartupEventArgs e) {
    string[] a = e.Args;
    if (a.Length > 2 && a[2].Length > 0) DockTheme.SetAccent(DockTheme.ParseAccent(a[2]), animate: false);
    var root = (FrameworkElement)System.Windows.Markup.XamlReader.Parse(File.ReadAllText(a[0]));
    if (root.FindName("Achievements") is AchievementsView view && a.Length > 4)
      view.Summary = AchievementStore.Load(a[3], a[4]);
    var w = new Window { Content = root, SizeToContent = SizeToContent.WidthAndHeight,
                         WindowStyle = WindowStyle.None, Left = -6000, ShowInTaskbar = false };
    w.Show();
    if (root.FindName("Toasts") is DockToastHost) {
      DockToasts.Show("Achievement unlocked", "Brick Wall  ·  20 G", seconds: 8, reward: true);
      DockToasts.Show("Build complete", "Recompiled 41,208 functions", seconds: 8);
    }
    var timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1.6) };
    timer.Tick += (_, _) => {
      timer.Stop();
      root.UpdateLayout();
      var bmp = new RenderTargetBitmap((int)root.ActualWidth, (int)root.ActualHeight, 96, 96, PixelFormats.Pbgra32);
      bmp.Render(root);
      var enc = new PngBitmapEncoder(); enc.Frames.Add(BitmapFrame.Create(bmp));
      using (var f = File.Create(a[1])) enc.Save(f);
      Shutdown(0);
    };
    timer.Start();
  }
}
