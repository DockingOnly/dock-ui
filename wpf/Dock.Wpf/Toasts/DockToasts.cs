// Launcher toasts, like the in-game ones (dock_toasts.cpp): glass cards stacked at the top
// centre, up to three at a time (the rest wait), springing in, with a thin bar along the bottom
// that runs down as the toast's time passes. Reward toasts (an unlock, a finished build) get
// the reward colour and a sweep of light; the rest get the game's accent.
//
// Put one host over the window's content, last in the root Grid so it draws on top:
//
//   <Grid>
//     ... the launcher ...
//     <dock:DockToastHost/>
//   </Grid>
//
// Then from anywhere, any thread:
//
//   DockToasts.Show("BUILD COMPLETE", "Recompiled 41,208 functions");
//   DockToasts.Show("ACHIEVEMENT UNLOCKED", "Brick Wall · 20 G", reward: true, icon: entry.Icon);

using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Shapes;

namespace DockUi;

public static class DockToasts
{
    /// <summary>Shows a toast on the most recently loaded host. Safe from any thread; does
    /// nothing if no host is loaded.</summary>
    public static void Show(string caption, string text, double seconds = 4.5, bool reward = false,
                            ImageSource? icon = null)
    {
        var host = DockToastHost.Current;
        if (host == null) return;
        if (host.Dispatcher.CheckAccess()) host.Show(caption, text, seconds, reward, icon);
        else host.Dispatcher.BeginInvoke(() => host.Show(caption, text, seconds, reward, icon));
    }
}

public sealed class DockToastHost : StackPanel
{
    /// <summary>The host DockToasts.Show uses: the last one loaded and still in a window.</summary>
    public static DockToastHost? Current { get; private set; }

    public int MaxVisible { get; set; } = 3;

    readonly Queue<Func<FrameworkElement>> waiting_ = new();
    int visible_;

    public DockToastHost()
    {
        HorizontalAlignment = HorizontalAlignment.Center;
        VerticalAlignment = VerticalAlignment.Top;
        Margin = new Thickness(0, 22, 0, 0);
        IsHitTestVisible = false;  // never in the way of the launcher
        Panel.SetZIndex(this, 1000);
        Loaded += (_, _) => Current = this;
        Unloaded += (_, _) => { if (Current == this) Current = null; };
    }

    public void Show(string caption, string text, double seconds = 4.5, bool reward = false,
                     ImageSource? icon = null)
    {
        waiting_.Enqueue(() => Build(caption, text, seconds, reward, icon));
        Pump();
    }

    void Pump()
    {
        while (visible_ < MaxVisible && waiting_.Count > 0)
        {
            var toast = waiting_.Dequeue()();
            visible_++;
            Children.Add(toast);
        }
    }

    FrameworkElement Build(string caption, string text, double seconds, bool reward, ImageSource? icon)
    {
        var tint = reward ? (Brush)FindResource("Dock.Reward") : null;

        // Content: an icon or a pip, the caption over the text.
        var row = new StackPanel { Orientation = Orientation.Horizontal };
        if (icon != null)
        {
            row.Children.Add(new Border
            {
                Width = 40, Height = 40, CornerRadius = new CornerRadius(10), Margin = new Thickness(0, 0, 12, 0),
                Background = new ImageBrush(icon) { Stretch = Stretch.UniformToFill },
                VerticalAlignment = VerticalAlignment.Center,
            });
        }
        else
        {
            var pip = new Ellipse { Width = 8, Height = 8, Margin = new Thickness(0, 0, 11, 0), VerticalAlignment = VerticalAlignment.Center };
            if (tint != null) pip.Fill = tint;
            else pip.SetResourceReference(Shape.FillProperty, "Dock.Accent");
            row.Children.Add(pip);
        }
        var words = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
        var cap = new TextBlock { Text = caption.ToUpperInvariant(), Style = (Style)FindResource("Dock.Caption") };
        if (tint != null) cap.Foreground = tint;
        words.Children.Add(cap);
        words.Children.Add(new TextBlock { Text = text, Style = (Style)FindResource("Dock.Body"), Margin = new Thickness(0, 2, 0, 0) });
        row.Children.Add(words);

        // The time bar along the bottom edge, inside the rounding.
        var bar = new Border
        {
            Height = 2, CornerRadius = new CornerRadius(1), VerticalAlignment = VerticalAlignment.Bottom,
            Margin = new Thickness(22, 0, 22, 5), Opacity = 0.7, RenderTransformOrigin = new Point(0, 0.5),
            RenderTransform = new ScaleTransform(1, 1),
        };
        if (tint != null) bar.Background = tint;
        else bar.SetResourceReference(Border.BackgroundProperty, "Dock.Accent");

        // A sweep of light across reward toasts, once.
        var sheen = new Border
        {
            CornerRadius = new CornerRadius(22), IsHitTestVisible = false, Opacity = reward ? 1 : 0,
            Background = new LinearGradientBrush
            {
                StartPoint = new Point(0, 0.5), EndPoint = new Point(1, 0.5),
                MappingMode = BrushMappingMode.RelativeToBoundingBox,
                GradientStops =
                {
                    new GradientStop(Color.FromArgb(0, 255, 255, 255), 0.0),
                    new GradientStop(Color.FromArgb(0x38, 255, 255, 255), 0.5),
                    new GradientStop(Color.FromArgb(0, 255, 255, 255), 1.0),
                },
                RelativeTransform = new TranslateTransform(-1, 0),
            },
        };

        var card = new ContentControl
        {
            Style = (Style)FindResource("Dock.Card"),
            Padding = new Thickness(18, 11, 22, 13),
            Content = row,
        };
        if (reward)
        {
            card.Background = new RadialGradientBrush(Color.FromArgb(0x30, 0xFF, 0xC9, 0x5C), Color.FromArgb(0, 0xFF, 0xC9, 0x5C))
            {
                Center = new Point(0.18, 0.12), GradientOrigin = new Point(0.18, 0.12), RadiusX = 0.75, RadiusY = 1.1,
            };
        }
        else
        {
            card.SetResourceReference(Control.BackgroundProperty, "Dock.AccentGlow");
        }

        var toast = new Grid
        {
            Margin = new Thickness(0, 0, 0, 10), MinWidth = 280, HorizontalAlignment = HorizontalAlignment.Center,
            RenderTransformOrigin = new Point(0.5, 0), Opacity = 0,
            RenderTransform = new TransformGroup { Children = { new ScaleTransform(0.94, 0.94), new TranslateTransform(0, -18) } },
            Children = { card, sheen, bar },
        };
        toast.Loaded += (_, _) => Animate(toast, bar, sheen, seconds, reward);
        return toast;
    }

    void Animate(Grid toast, Border bar, Border sheen, double seconds, bool reward)
    {
        var group = (TransformGroup)toast.RenderTransform;
        var scale = (ScaleTransform)group.Children[0];
        var move = (TranslateTransform)group.Children[1];
        var spring = new BackEase { EasingMode = EasingMode.EaseOut, Amplitude = 0.35 };
        var outEase = new CubicEase { EasingMode = EasingMode.EaseOut };
        var inEase = new CubicEase { EasingMode = EasingMode.EaseIn };
        var arrive = TimeSpan.FromSeconds(0.45);

        // In: drops into place with a small overshoot, like the in-game toasts.
        toast.BeginAnimation(OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromSeconds(0.25)) { EasingFunction = outEase });
        move.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(-18, 0, arrive) { EasingFunction = spring });
        scale.BeginAnimation(ScaleTransform.ScaleXProperty, new DoubleAnimation(0.94, 1, arrive) { EasingFunction = spring });
        scale.BeginAnimation(ScaleTransform.ScaleYProperty, new DoubleAnimation(0.94, 1, arrive) { EasingFunction = spring });

        // The time bar runs down; rewards get their sweep of light just after arriving.
        ((ScaleTransform)bar.RenderTransform).BeginAnimation(ScaleTransform.ScaleXProperty,
            new DoubleAnimation(1, 0, TimeSpan.FromSeconds(seconds)));
        if (reward && sheen.Background is LinearGradientBrush b && b.RelativeTransform is TranslateTransform t)
        {
            t.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(-1, 1, TimeSpan.FromSeconds(0.9))
            {
                BeginTime = TimeSpan.FromSeconds(0.3), EasingFunction = new SineEase { EasingMode = EasingMode.EaseInOut },
            });
        }

        // Out: fades and lifts away, faster than it came, then makes room.
        var leave = TimeSpan.FromSeconds(0.35);
        var outAt = TimeSpan.FromSeconds(seconds);
        var fade = new DoubleAnimation(0, leave) { BeginTime = outAt, EasingFunction = inEase };
        fade.Completed += (_, _) =>
        {
            Children.Remove(toast);
            visible_--;
            Pump();
        };
        move.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(-10, leave) { BeginTime = outAt, EasingFunction = inEase },
            HandoffBehavior.Compose);
        toast.BeginAnimation(OpacityProperty, fade, HandoffBehavior.Compose);
    }
}
