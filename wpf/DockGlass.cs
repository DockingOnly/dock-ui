// Dock UI for WPF: real frosted glass. A card blurs whatever sits behind it.
//
// The in-game glass can't blur (that would need a render pass in the SDK), so there it leans on
// a darker body. A launcher can do better: every Dock.Card draws a live, blurred copy of the
// launcher's background behind its glass.
//
// Mark the background once, on the window's root; every card inside picks it up:
//
//   <Grid dock:Glass.Backdrop="{Binding ElementName=Art}">
//     <Image x:Name="Art" Source="..."/>          <!-- the game art, behind everything -->
//     <ContentControl Style="{StaticResource Dock.Card}"> ... </ContentControl>
//   </Grid>
//
// The backdrop must not contain the cards (a card can't blur itself); make it a sibling layer.
// Without a backdrop a card falls back to the in-game look.
//
// Add this file to the launcher project next to DockTheme.xaml and DockTheme.cs.

using System;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Effects;
using System.Windows.Shapes;

namespace DockUi;

public static class Glass
{
    /// <summary>The element cards blur behind themselves. Inherited, so set it on a root.</summary>
    public static readonly DependencyProperty BackdropProperty = DependencyProperty.RegisterAttached(
        "Backdrop", typeof(Visual), typeof(Glass),
        new FrameworkPropertyMetadata(null, FrameworkPropertyMetadataOptions.Inherits));

    public static Visual? GetBackdrop(DependencyObject o) => (Visual?)o.GetValue(BackdropProperty);
    public static void SetBackdrop(DependencyObject o, Visual? value) => o.SetValue(BackdropProperty, value);
}

/// <summary>
/// Draws the part of <see cref="Source"/> that lies behind it, blurred, clipped to a rounded
/// rectangle. Used inside the Dock.Card template; follows the card as it moves or resizes.
/// </summary>
public sealed class GlassBackdrop : FrameworkElement
{
    public static readonly DependencyProperty SourceProperty = DependencyProperty.Register(
        nameof(Source), typeof(Visual), typeof(GlassBackdrop),
        new FrameworkPropertyMetadata(null, (o, _) => ((GlassBackdrop)o).OnSourceChanged()));

    public static readonly DependencyProperty CornerRadiusProperty = DependencyProperty.Register(
        nameof(CornerRadius), typeof(double), typeof(GlassBackdrop),
        new FrameworkPropertyMetadata(22.0, FrameworkPropertyMetadataOptions.AffectsArrange));

    public static readonly DependencyProperty BlurRadiusProperty = DependencyProperty.Register(
        nameof(BlurRadius), typeof(double), typeof(GlassBackdrop),
        new FrameworkPropertyMetadata(28.0, (o, e) => ((GlassBackdrop)o).blur_.Radius = (double)e.NewValue));

    public Visual? Source
    {
        get => (Visual?)GetValue(SourceProperty);
        set => SetValue(SourceProperty, value);
    }

    public double CornerRadius
    {
        get => (double)GetValue(CornerRadiusProperty);
        set => SetValue(CornerRadiusProperty, value);
    }

    public double BlurRadius
    {
        get => (double)GetValue(BlurRadiusProperty);
        set => SetValue(BlurRadiusProperty, value);
    }

    readonly Rectangle surface_;
    readonly VisualBrush brush_;
    readonly BlurEffect blur_;

    public GlassBackdrop()
    {
        IsHitTestVisible = false;
        brush_ = new VisualBrush
        {
            ViewboxUnits = BrushMappingMode.Absolute,
            ViewportUnits = BrushMappingMode.RelativeToBoundingBox,
            Viewport = new Rect(0, 0, 1, 1),
            Stretch = Stretch.Fill,
            TileMode = TileMode.None,
        };
        blur_ = new BlurEffect { Radius = BlurRadius, KernelType = KernelType.Gaussian };
        // The blurred copy is larger than the card by the blur radius on every side, so the
        // card's edges get real neighbours to blur with instead of fading to transparent.
        surface_ = new Rectangle { Fill = brush_, Effect = blur_ };
        AddVisualChild(surface_);
        LayoutUpdated += (_, _) => UpdateViewbox();
    }

    protected override int VisualChildrenCount => Source == null ? 0 : 1;
    protected override Visual GetVisualChild(int index) => surface_;

    protected override Size MeasureOverride(Size available) => new(0, 0);

    protected override Size ArrangeOverride(Size final)
    {
        double r = BlurRadius;
        surface_.Arrange(new Rect(-r, -r, final.Width + 2 * r, final.Height + 2 * r));
        double cr = Math.Min(CornerRadius, Math.Min(final.Width, final.Height) / 2);
        Clip = new RectangleGeometry(new Rect(final), cr, cr);
        UpdateViewbox();
        return final;
    }

    void OnSourceChanged()
    {
        brush_.Visual = Source;
        InvalidateArrange();
        InvalidateVisual();
    }

    // Points the brush at the part of the backdrop behind this element (plus the overhang).
    void UpdateViewbox()
    {
        if (Source == null || !IsVisible || ActualWidth <= 0 || ActualHeight <= 0)
        {
            return;
        }
        // A backdrop that holds this card would draw the card into its own glass, forever.
        if (PresentationSource.FromVisual(this) == null || Source.IsAncestorOf(this) || !SharesRoot(Source))
        {
            return;
        }
        double r = BlurRadius;
        Rect box;
        try
        {
            box = TransformToVisual(Source).TransformBounds(
                new Rect(-r, -r, ActualWidth + 2 * r, ActualHeight + 2 * r));
        }
        catch (InvalidOperationException)
        {
            return;  // not in the same tree (yet)
        }
        if (brush_.Viewbox != box)
        {
            brush_.Viewbox = box;
        }
    }

    bool SharesRoot(Visual other)
    {
        DependencyObject a = this, b = other;
        while (VisualTreeHelper.GetParent(a) is { } pa) a = pa;
        while (VisualTreeHelper.GetParent(b) is { } pb) b = pb;
        return ReferenceEquals(a, b);
    }
}
