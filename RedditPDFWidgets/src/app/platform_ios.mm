#include "platform.h"

#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#import <QuickLook/QuickLook.h>
#import <UIKit/UIKit.h>

using namespace Qt::StringLiterals;

@interface PdfPreview : NSObject <QLPreviewControllerDataSource>
@property (nonatomic, strong) NSURL *file;
@end

@implementation PdfPreview
- (NSInteger)numberOfPreviewItemsInPreviewController:(QLPreviewController *)controller
{
    return 1;
}
- (id<QLPreviewItem>)previewController:(QLPreviewController *)controller previewItemAtIndex:(NSInteger)index
{
    return self.file;
}
@end

static UIViewController *topController()
{
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class])
            continue;
        for (UIWindow *window in ((UIWindowScene *)scene).windows) {
            if (!window.isKeyWindow)
                continue;
            UIViewController *top = window.rootViewController;
            while (top.presentedViewController)
                top = top.presentedViewController;
            return top;
        }
    }
    return nil;
}

static QString present(UIViewController *controller)
{
    UIViewController *top = topController();
    if (!top)
        return u"Couldn't show the file."_s;
    [top presentViewController:controller animated:YES completion:nil];
    return {};
}

// The app's folder in the Files app ("On My iPhone"); see UIFileSharingEnabled in Info.plist.
QString Platform::defaultOutDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

QString Platform::displayPath(const QString &path)
{
    const QString documents = defaultOutDir();
    if (!path.startsWith(documents))
        return path;
    const QString device = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad ? u"iPad"_s : u"iPhone"_s;
    return u"Files › On My "_s + device + u" › Reddit PDF"_s + path.mid(documents.size()).replace(u'/', u" › "_s);
}

QString Platform::openFile(const QString &path)
{
    if (!QFile::exists(path))
        return u"The file isn't there any more."_s;
    static PdfPreview *source = [[PdfPreview alloc] init]; // the controller doesn't keep it
    source.file = [NSURL fileURLWithPath:path.toNSString()];
    QLPreviewController *preview = [[QLPreviewController alloc] init];
    preview.dataSource = source;
    return present(preview);
}

QString Platform::shareFile(const QString &path)
{
    if (!QFile::exists(path))
        return u"The file isn't there any more."_s;
    UIActivityViewController *share =
        [[UIActivityViewController alloc] initWithActivityItems:@[ [NSURL fileURLWithPath:path.toNSString()] ] applicationActivities:nil];
    // On an iPad it is a popover, which must point somewhere.
    UIView *view = topController().view;
    share.popoverPresentationController.sourceView = view;
    share.popoverPresentationController.sourceRect = CGRectMake(CGRectGetMidX(view.bounds), CGRectGetMidY(view.bounds), 1, 1);
    share.popoverPresentationController.permittedArrowDirections = 0;
    return present(share);
}

QString Platform::revealFile(const QString &)
{
    return {};
}

void Platform::keepAwake(bool on)
{
    UIApplication.sharedApplication.idleTimerDisabled = on;
}
