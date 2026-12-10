// Dock UI's styles in one line of App.xaml:
//
//   <Application.Resources>
//     <ResourceDictionary>
//       <ResourceDictionary.MergedDictionaries>
//         <dock:DockResources/>          <!-- xmlns:dock="clr-namespace:DockUi;assembly=Dock.Wpf" -->
//       </ResourceDictionary.MergedDictionaries>
//       ... the launcher's own resources ...
//     </ResourceDictionary>
//   </Application.Resources>

using System.Windows;

namespace DockUi;

public class DockResources : ResourceDictionary
{
    public DockResources()
    {
        Source = new Uri("pack://application:,,,/Dock.Wpf;component/Themes/DockTheme.xaml", UriKind.Absolute);
    }
}
